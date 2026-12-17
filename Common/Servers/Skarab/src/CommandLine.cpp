// $Id: CommandLine.cpp,v 1.3 2011-05-12 14:14:31 c.migoni Exp $

#include <LogFilter.h>
#include "CommandLine.h"
#include <Definitions.h>
#include <limits>
#include <cstdlib>

_IRA_LOGFILTER_IMPORT;

CCommandLine::CCommandLine(ContainerServices *service) : m_services(service)
{
    m_configuration = NULL;
    m_backendStatus = 0;
    setStatusField(CMDLINERROR);
    m_sectionsNumber = m_inputsNumber = m_beams = 0;
    m_stokes = m_SkarabInitialized = m_calSwitchingEnabled = false;
    m_TsysRange_freq = m_TsysRange_bw = 0.0;
    m_freq = m_startFreq = 0.0;
    m_sampleSize = SAMPLESIZE;
}


CCommandLine::~CCommandLine() = default;

void CCommandLine::Init(CConfiguration *config)
{
    AUTO_TRACE("CCommandLine::Init()");
    m_configuration = config;
    openChannel();

    m_totalPower = Backends::TotalPower::_nil();
    try {
        m_totalPower = m_services->getComponent<Backends::TotalPower>("BACKENDS/TotalPower");
    }
    catch (maciErrType::CannotGetComponentExImpl& ex) {
        _ADD_BACKTRACE(ComponentErrors::CouldntGetComponentExImpl,Impl,ex,"CCommandLine::Init()");
        Impl.setComponentName("BACKENDS/TotalPower");
        throw Impl;
    }
    m_receiversBoss = Receivers::ReceiversBoss::_nil();
    try {
        m_receiversBoss = m_services->getComponent<Receivers::ReceiversBoss>("RECEIVERS/Boss");
    }
    catch (maciErrType::CannotGetComponentExImpl& ex) {
        _ADD_BACKTRACE(ComponentErrors::CouldntGetComponentExImpl,Impl,ex,"CCommandLine::Init()");
        Impl.setComponentName("RECEIVERS/Boss");
        throw Impl;
    }
    const char* station = std::getenv("STATION");
    const char* superVisorName;
    if (station && std::string(station) == "SRT") superVisorName = GAVINO;
    else if (station && std::string(station) == "Medicina") superVisorName = PALMIRO;
    else {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::Init()");
        impl.setReason("Missing or unsupported STATION for SKARAB");
        throw impl;
    }
    m_Scheduler = Management::Scheduler::_nil ();
    try {
        m_Scheduler = m_services->getComponent < Management::Scheduler > (superVisorName);
    }
    catch (maciErrType::CannotGetComponentExImpl & ex)
    {
        _ADD_BACKTRACE (ComponentErrors::CouldntGetComponentExImpl, Impl, ex, "CommandLine::Init()");
        Impl.setComponentName (superVisorName);
        throw Impl;
    }
}

void CCommandLine::stopSubscan()
{
    // Both sendStop and terminate can close the same subscan.
    if (m_stopConfirmed) return;
    sendBackendCommand(Command::stop());
    m_stopConfirmed = true;
}

void CCommandLine::stopDataAcquisition()
{
    stopSubscan();
    clearStatusField(BUSY);
    clearStatusField(SUSPEND);
    clearStatusField(SAMPLING);
    ACS_LOG(LM_FULL_INFO,"CCommandLine::stopDataAcquisition()",(LM_NOTICE,"TRANSFER_JOB_STOPPED"));
}

void CCommandLine::setPointingSampling(bool sampling)
{
    if (sampling) {
        clearStatusField(SUSPEND);
        setStatusField(SAMPLING);
    }
    else {
        clearStatusField(SAMPLING);
        setStatusField(SUSPEND);
    }
}

void CCommandLine::finishPointing()
{
    clearStatusField(BUSY);
    clearStatusField(SUSPEND);
    clearStatusField(SAMPLING);
}

void CCommandLine::endSchedule()
{
    sendBackendCommand(Command::endSchedule());
    m_receiverActive = false;
    finishPointing();
    ACS_LOG(LM_FULL_INFO,"CCommandLine::endSchedule()",(LM_NOTICE,"SKARAB_SCHEDULE_ENDED"));
}

void CCommandLine::backendPark()
{
    checkIdle();
    sendBackendCommand(Command::backendPark());
    invalidateConfiguration();
    ACS_LOG(LM_FULL_INFO,"CCommandLine::backendPark()",(LM_NOTICE,"SKARAB_PARKED"));
}

void CCommandLine::freezeCalibration()
{
    requireInitialized();
    sendBackendCommand(Command::freezeCalibration());
    ACS_LOG(LM_FULL_INFO,"CCommandLine::freezeCalibration()",(LM_NOTICE,"SKARAB_CALIBRATION_FROZEN"));
}

void CCommandLine::stopDataAcquisitionForced() throw (BackendsErrors::ConnectionExImpl,BackendsErrors::NakExImpl,
        ComponentErrors::SocketErrorExImpl,ComponentErrors::TimeoutExImpl,ComponentErrors::NotAllowedExImpl)
{
}


void CCommandLine::startDataAcquisition() throw (BackendsErrors::BackendBusyExImpl,BackendsErrors::ConnectionExImpl,
        BackendsErrors::NakExImpl,ComponentErrors::SocketErrorExImpl,ComponentErrors::TimeoutExImpl)
{
    AUTO_TRACE("CCommandLine::startDataAcquisition()");
    m_stopConfirmed = false;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::startDataAcquisition()",(LM_NOTICE,"SKARAB_TRANSFER_PREPARED"));
    setStatusField(CCommandLine::BUSY); // sets the component status to busy
    setStatusField(CCommandLine::SUSPEND); // sets the component status to transfer job suspended......
}

ACS::Time CCommandLine::resumeDataAcquisition(const ACS::Time& startT)
{
    TIMEVALUE now;
    TIMEVALUE epoch;
    long waitSec,waitMicro;
    DDWORD diff;
    ACS::Time expectedTime;
    AUTO_TRACE("CCommandLine::resumeDataAcquisition()");
    /*if ( !(m_backendStatus & (1 << SUSPEND)) || !getIsBusy()) {
        _EXCPT(ComponentErrors::NotAllowedExImpl,impl,"CCommandLine::resumeDataAcquisition()");
        impl.setReason("transfer job cannot be resumed in present configuration");
        throw impl;
    }*/
    // check that the backend latency in preparing the data transfer is respected......
    if (startT==0) { // immediate start
        IRA::CIRATools::getTime(epoch); //...so take the present time
    }
    else {
        epoch.value(startT);
        IRA::CIRATools::getTime(now);
        if (startT<=now.value().value) {
            ACS_LOG(LM_FULL_INFO,"CCommandLine::resumeDataAcquisition()",(LM_WARNING,"START_TIME_ALREADY_ELAPSED"));
        }
    }
    diff=IRA::CIRATools::timeDifference(epoch,m_acquisitionStartEpoch);
    if (diff<m_configuration->getDataLatency()) { //wait until the latency time is elapsed......
        double waitTime;
        waitMicro=m_configuration->getDataLatency()-diff;
        waitTime=((double)waitMicro/1000000.0);
        waitSec=(long)waitTime;
        waitMicro%=1000000;
        ACS_LOG(LM_FULL_INFO,"CCommandLine::resumeDataAcquisition()",(LM_WARNING,"BACKEND_LATENCY_NOT_MATCHED,WAITING %3.2lf sec",waitTime));
        IRA::CIRATools::Wait(waitSec,waitMicro);
        expectedTime=m_acquisitionStartEpoch.value().value+m_configuration->getDataLatency()*10;
    }
    else {
        expectedTime=epoch.value().value;
    }
    requireInitialized();
    m_stopConfirmed = false; // A lost start reply still requires a stop.
    sendBackendCommand(Command::start());
    clearStatusField(SUSPEND);
    setStatusField(SAMPLING);
    ACS_LOG(LM_FULL_INFO,"CCommandLine::resumeDataAcquisition()",(LM_NOTICE,"TRANSFER_JOB_RESUMED"));
    return expectedTime;
}

void CCommandLine::suspendDataAcquisition()
{
    AUTO_TRACE("CCommandLine::suspendDataAcquisition()");
    stopSubscan();
    setStatusField(SUSPEND);
    clearStatusField(SAMPLING);
    ACS_LOG(LM_FULL_INFO,"CCommandLine::suspendDataAcquisition()",(LM_NOTICE,"TRANSFER_JOB_SUSPENDED"));
}

void CCommandLine::setAttenuation(const long&inputId, const double& attenuation)
{
    AUTO_TRACE("CCommandLine::setAttenuation()");
    if (inputId < 0 || inputId >= MAX_SECTION_NUMBER) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl,impl,"CCommandLine::setAttenuation()");
        impl.setReason("the input identifier is out of range");
        throw impl;
    }
    if (attenuation>=0) { // // the user ask for a new value
        if  (attenuation<MIN_ATTENUATION) {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setAttenuation()");
            impl.setValueName("attenuation");
            impl.setValueLimit(MIN_ATTENUATION);
            throw impl;
        }
        else if (attenuation>MAX_ATTENUATION) {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setAttenuation()");
            impl.setValueName("attenuation");
            impl.setValueLimit(MAX_ATTENUATION);
            throw impl;
        }
        try {
            m_totalPower->setAttenuation(inputId, attenuation);
        } catch (ComponentErrors::ComponentErrorsEx& ex) {
            _ADD_BACKTRACE(ComponentErrors::OperationErrorExImpl, impl, ex, "CCommandLine::setAttenuation()");
            impl.setReason("TotalPower rejected the SKARAB attenuation");
            throw impl;
        } catch (BackendsErrors::BackendsErrorsEx& ex) {
            _ADD_BACKTRACE(ComponentErrors::OperationErrorExImpl, impl, ex, "CCommandLine::setAttenuation()");
            impl.setReason("TotalPower rejected the SKARAB attenuation");
            throw impl;
        } catch (CORBA::SystemException& ex) {
            _EXCPT(ComponentErrors::CORBAProblemExImpl, impl, "CCommandLine::setAttenuation()");
            impl.setName(ex._name());
            impl.setMinor(ex.minor());
            throw impl;
        }
        m_attenuation[inputId] = attenuation;
        ACS_LOG(LM_FULL_INFO,"CCommandLine::setAttenuation()",(LM_NOTICE,"TOTALPOWER_ATTENUATION INPUT=%ld,ATTENUATION=%lf",inputId,attenuation));
    }
}

void CCommandLine::setTsysRange(const double& freq, const double& bw) throw            (BackendsErrors::BackendBusyExImpl,ComponentErrors::ValidationErrorExImpl,ComponentErrors::ValueOutofRangeExImpl,BackendsErrors::NakExImpl,
        ComponentErrors::SocketErrorExImpl,ComponentErrors::TimeoutExImpl,BackendsErrors::ConnectionExImpl)
{
    AUTO_TRACE("CCommandLine::setTsysRange()");
    m_TsysRange_freq = freq;
    m_TsysRange_bw = bw;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::setTsysRange()",(LM_NOTICE,"TSYS RANGE FREQUENCY = %lf, BANDWIDTH = %lf",m_TsysRange_freq,m_TsysRange_bw));

}

void CCommandLine::setConfiguration(const long& inputId,const double& freq,const double& bw,const long& feed,const long& pol, const double& sr,const long& bins)
{
    AUTO_TRACE("CCommandLine::setConfiguration()");
    double newBW,newSR,newFreq;
    long newBins, newFeed, newPol;
    checkIdle();
    requireInitialized();
    if (inputId < 0 || inputId >= m_sectionsNumber) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl,impl,"CCommandLine::setConfiguration()");
        impl.setReason("the section identifier is out of range");
        throw impl;
    }
    if (bw>=0) { // the user ask for a new value
        if (bw<MIN_BAND_WIDTH)  {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
            impl.setValueName("bandWidth");
            impl.setValueLimit(MIN_BAND_WIDTH);
            throw impl;
        }
        else if (bw>MAX_BAND_WIDTH) {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
            impl.setValueName("bandWidth");
            impl.setValueLimit(MAX_BAND_WIDTH);
            throw impl;
        }
        newBW=bw;
    }
    else { // else keep the present value
        newBW=m_bandWidth[inputId];
    }
    if (sr>=0) {// the user ask for a new value
        if ((sr > MAX_SAMPLE_RATE) || (sr != 2*newBW)) {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
            impl.setValueName("sampleRate");
            impl.setValueLimit(MAX_SAMPLE_RATE);
            throw impl;
        }
        newSR=sr;
    }
    else {
        newSR=m_sampleRate[inputId];
    }

    if (freq >= 0) { // the user ask for a new value
        if (freq >= MIN_FREQUENCY && freq <= MAX_FREQUENCY) {
            newFreq = freq;
        }
        else {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
            impl.setValueName("freq");
            throw impl;
        }
    }
    else
        newFreq = m_frequency[inputId];

    if (feed >= 0) { // the user ask for a new value
        if (feed != 0) { // BUT for the moment is it possible to use ONLY feed 0
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
            impl.setValueName("feed");
            throw impl;
        }
        newFeed = feed;
    }
    else
        newFeed = m_feedNumber[inputId];

    if (pol >= 0) { // the user ask for a new value
        if ((pol == 0) || (pol == 1)) { // LCP or RCP
            newPol = pol;
        }
        if (pol == 2) { // FULL STOKES
            newPol = pol;
        }
        if (pol >= 3) {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
                impl.setValueName("pol");
                throw impl;
        }
        newPol = pol;
    }
    else
        newPol = m_polarization[inputId];


    if (bins>=0) { // the user ask for a new value
        if (bins <  MIN_BINS || bins >  MAX_BINS) {
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
            impl.setValueName("bins");
            /*if (bins != MIN_BINS)
                impl.setValue(MIN_BINS);
            if (bins != MAX_BINS)
                impl.setValue(MAX_BINS);*/
            throw impl;
        }
        newBins=bins;
    }
    else
        newBins = m_bins[inputId];

    try {
        sendBackendCommand(Command::setSection(inputId, newFreq, newBW, newFeed, newPol, newSR, newBins));
    } catch (...) {
        // A failed hardware reconfiguration can leave the old section unusable.
        invalidateConfiguration();
        throw;
    }
    for (long j = 0; j < m_sectionsNumber; ++j) m_sampleRate[j] = newSR;
    m_commonSampleRate = newSR;
    const long first = m_stokes ? 2 * inputId : inputId;
    m_frequency[first] = newFreq;
    m_bandWidth[first] = newBW;
    if (m_stokes) {
        m_frequency[first + 1] = newFreq;
        m_bandWidth[first + 1] = newBW;
    }
    m_feedNumber[inputId] = newFeed;
    m_bins[inputId] = newBins;
    m_polarization[inputId] = static_cast<Backends::TPolarization>(newPol);
    ACS_LOG(LM_FULL_INFO, "CCommandLine::setConfiguration()",
            (LM_NOTICE,"SECTION_CONFIGURED %ld,FREQ=%lf,BW=%lf,FEED=%ld,POL=%ld,SR=%lf,BINS=%ld",
             inputId,newFreq,newBW,newFeed,newPol,newSR,newBins));
}

void CCommandLine::getZeroTPI(DWORD *tpi) throw (ComponentErrors::TimeoutExImpl,BackendsErrors::ConnectionExImpl,
        ComponentErrors::SocketErrorExImpl,BackendsErrors::NakExImpl,BackendsErrors::MalformedAnswerExImpl,
        BackendsErrors::BackendBusyExImpl)
{
    /*AUTO_TRACE("CCommandLine::getZeroTPI()");
    int res;
    WORD len;
    char sBuff[SENDBUFFERSIZE];
    char rBuff[RECBUFFERSIZE];
    long integration;
    bool busy=getIsBusy();
    long waitTime=0;
    if (busy) {
        _EXCPT(BackendsErrors::BackendBusyExImpl,impl,"CCommandLine::getZeroTPI()");
        throw impl;
    }
    if (!checkConnection()) {
        _THROW_EXCPT(BackendsErrors::ConnectionExImpl,"CCommandLine::getZeroTPI()");
    }
    integration=(long)round(1.0/ (m_commonSampleRate*1000.0));
    //res=getConfiguration(); // refresh the m_currentSampleRate..........
    if (res>0) { // load OK
        // do nothing
    }
    _CHECK_ERRORS("CommandLine::getZeroTPI()");
    //if the requested integration is not equal to the current sample rate (given is milliseconds as a sample period)
    // or the integration time must be forced...and the backend is not busy. Then set the correct sample rate....
    if ((integration!=m_currentSampleRate) || (m_setTpiIntegration)) {
        len=CProtocol::setIntegrationTime(sBuff,integration); // get the buffer
        if ((res=sendBuffer(sBuff,len))==SUCCESS) {
            res=receiveBuffer(rBuff,RECBUFFERSIZE);
        }
        if (res>0) { // operation was ok.
            if (!CProtocol::isAck(rBuff)) {
                    _THROW_EXCPT(BackendsErrors::NakExImpl,"CCommandLine::getZeroTPI()");
            }
        }
        else if (res==FAIL) {
            _EXCPT_FROM_ERROR(ComponentErrors::IRALibraryResourceExImpl,dummy,m_Error);
            dummy.setCode(m_Error.getErrorCode());
            dummy.setDescription((const char*)m_Error.getDescription());
            m_Error.Reset();
            _THROW_EXCPT_FROM_EXCPT(ComponentErrors::SocketErrorExImpl,dummy,"CCommandLine::getZeroTPI()");
        }
        else if (res==WOULDBLOCK) {
            _THROW_EXCPT(ComponentErrors::TimeoutExImpl,"CCommandLine::getZeroTPI()");
        }
        else {
            _THROW_EXCPT(BackendsErrors::ConnectionExImpl,"CCommandLine::getZeroTPI()");
        }
        m_setTpiIntegration=false;
        waitTime=1000000+integration*2000; // //wait time in microseconds...we should wait 2 seconds plus twice the integration time (which is given in milliseconds).
    }
    //  connect the backend to the 50ohm
    len=CProtocol::setZeroInput(sBuff,true); // get the buffer
    if ((res=sendBuffer(sBuff,len))==SUCCESS) {
        res=receiveBuffer(rBuff,RECBUFFERSIZE);
    }
    if (res>0) { // operation was ok.
        if (!CProtocol::isAck(rBuff)) {
            _THROW_EXCPT(BackendsErrors::NakExImpl,"CCommandLine::getZeroTPI()");
        }
    }
    else if (res==FAIL) {
        _EXCPT_FROM_ERROR(ComponentErrors::IRALibraryResourceExImpl,dummy,m_Error);
        dummy.setCode(m_Error.getErrorCode());
        dummy.setDescription((const char*)m_Error.getDescription());
        m_Error.Reset();
        _THROW_EXCPT_FROM_EXCPT(ComponentErrors::SocketErrorExImpl,dummy,"CCommandLine::getZeroTPI()");
    }
    else if (res==WOULDBLOCK) {
        _THROW_EXCPT(ComponentErrors::TimeoutExImpl,"CCommandLine::getZeroTPI()");
    }
    else {
        _THROW_EXCPT(BackendsErrors::ConnectionExImpl,"CCommandLine::getZeroTPI()");
    }
    waitTime+=integration*2000;
    if (waitTime>0) IRA::CIRATools::Wait(waitTime);
    // now read the total power
    len=CProtocol::getSample(sBuff); // get the buffer
    if ((res=sendBuffer(sBuff,len))==SUCCESS) {
        res=receiveBuffer(rBuff,RECBUFFERSIZE);
    }
    if (res>0) { // operation was ok.
        if (!CProtocol::decodeData(rBuff,tpi,m_configuration->getBoardsNumber(),m_sectionsNumber,m_boards)) {
            _THROW_EXCPT(BackendsErrors::MalformedAnswerExImpl,"CCommandLine::getZeroTPI()");
        }
        for (int j=0;j<m_sectionsNumber;j++) {
            m_tpiZero[j]=(double)tpi[j]/(double)integration;
        }
    }
    else if (res==FAIL) {
        _EXCPT_FROM_ERROR(ComponentErrors::IRALibraryResourceExImpl,dummy,m_Error);
        dummy.setCode(m_Error.getErrorCode());
        dummy.setDescription((const char*)m_Error.getDescription());
        m_Error.Reset();
        _THROW_EXCPT_FROM_EXCPT(ComponentErrors::SocketErrorExImpl,dummy,"CCommandLine::getZeroTPI()");
    }
    else if (res==WOULDBLOCK) {
        _THROW_EXCPT(ComponentErrors::TimeoutExImpl,"CCommandLine::getZeroTPI()");
    }
    else {
        _THROW_EXCPT(BackendsErrors::ConnectionExImpl,"CCommandLine::getZeroTPI()");
    }
    // now return to the default attenuation level
    len=CProtocol::setZeroInput(sBuff,false); // get the buffer
    if ((res=sendBuffer(sBuff,len))==SUCCESS) {
        res=receiveBuffer(rBuff,RECBUFFERSIZE);
    }
    if (res>0) { // operation was ok.
        if (!CProtocol::isAck(rBuff)) {
            _THROW_EXCPT(BackendsErrors::NakExImpl,"CCommandLine::getZeroTPI()");
        }
    }
    else if (res==FAIL) {
        _EXCPT_FROM_ERROR(ComponentErrors::IRALibraryResourceExImpl,dummy,m_Error);
        dummy.setCode(m_Error.getErrorCode());
        dummy.setDescription((const char*)m_Error.getDescription());
        m_Error.Reset();
        _THROW_EXCPT_FROM_EXCPT(ComponentErrors::SocketErrorExImpl,dummy,"CCommandLine::getZeroTPI()");
    }
    else if (res==WOULDBLOCK) {
        _THROW_EXCPT(ComponentErrors::TimeoutExImpl,"CCommandLine::getZeroTPI()");
    }
    else {
        _THROW_EXCPT(BackendsErrors::ConnectionExImpl,"CCommandLine::getZeroTPI()");
    }*/
}

void CCommandLine::getTpi(ACS::doubleSeq& tpi)
{
    getSample(tpi,false);
}

void CCommandLine::getZero(ACS::doubleSeq& tpi)
{
    getSample(tpi,true);
}

void CCommandLine::getSample(ACS::doubleSeq& tpi, bool zero)
{
    requireInitialized();
    const auto reply = sendBackendCommand(Command::getTpi(m_TsysRange_freq, m_TsysRange_bw));
    // Publish only after validating the entire vector, including both polarizations.
    tpi.length(m_inputsNumber);
    for (long j = 0; j < m_inputsNumber; ++j) {
        tpi[j] = zero ? 0.0 : reply.samples[j];
        if (zero) m_tpiZero[j] = 0.0;
    }
}

void CCommandLine::getRms(ACS::doubleSeq& rms)
{
    requireInitialized();
    const auto reply = sendBackendCommand(Command::getRms());
    rms.length(m_inputsNumber);
    for (long j = 0; j < m_inputsNumber; ++j) rms[j] = reply.samples[j];
}

void CCommandLine::setDefaultConfiguration(const IRA::CString & config) throw (ComponentErrors::TimeoutExImpl,BackendsErrors::ConnectionExImpl,
        ComponentErrors::SocketErrorExImpl,BackendsErrors::NakExImpl,BackendsErrors::MalformedAnswerExImpl,BackendsErrors::ReplyNotValidExImpl,BackendsErrors::BackendFailExImpl)
{
    AUTO_TRACE("CCommandLine::setDefaultConfiguration()");
    if (config.Compare("SKARAB_1")==0 || config.Compare("SKARAB_3")==0 || config.Compare("SKARAB_5")==0 || config.Compare("SKARAB_6")==0 || config.Compare("SKARAB_7")==0 || config.Compare("SKARAB_8")==0 || 
            config.Compare("SKARAB_9")==0 || config.Compare("SKARAB_10")==0 || config.Compare("SKARAB_12")==0 || config.Compare("SKARAB_14")==0 || config.Compare("SKARAB_16")==0 || config.Compare("SKARAB_18")==0
	    || config.Compare("SKARAB_20")==0 || config.Compare("SKARAB_22")==0 || config.Compare("SKARAB_24")==0 || config.Compare("SKARAB_26")==0 || config.Compare("SKARAB_28")==0 || config.Compare("SKARAB_30")==0
        || config.Compare("SKARAB_32")==0 || config.Compare("SKARAB_34")==0) {
        m_inputsNumber=m_sectionsNumber;
        m_stokes=false;
    }
    if (config.Compare("SKARAB_2")==0 || config.Compare("SKARAB_4")==0 || config.Compare("SKARAB_11")==0 || config.Compare("SKARAB_5")==0 || config.Compare("SKARAB_6")==0
            || config.Compare("SKARAB_7")==0 || config.Compare("SKARAB_8")==0 || config.Compare("SKARAB_9")==0 || config.Compare("SKARAB_11")==0 || config.Compare("SKARAB_13")==0
	    || config.Compare("SKARAB_15")==0 || config.Compare("SKARAB_17")==0 || config.Compare("SKARAB_19")==0 || config.Compare("SKARAB_21")==0 || config.Compare("SKARAB_23")==0
	    || config.Compare("SKARAB_25")==0 || config.Compare("SKARAB_27")==0 || config.Compare("SKARAB_29")==0 || config.Compare("SKARAB_31")==0 || config.Compare("SKARAB_33")==0) {
        m_inputsNumber=m_sectionsNumber;
        m_sectionsNumber=m_sectionsNumber/2;
        m_stokes=true;
    }
}

void CCommandLine::setTargetFileName(const char *conf)
{
    m_targetFileName = (const char*)conf;
}

void CCommandLine::sendTargetFileName()
{
    sendBackendCommand(Command::setFilename((const char*)m_targetFileName));
    ACS_LOG(LM_FULL_INFO,"CCommandLine::sendTargetFileName()",(LM_NOTICE,"SKARAB_FILENAME_ACCEPTED"));
}

void CCommandLine::setup(const char *conf)
{
    checkIdle();
    CConfiguration::TBackendSetup setup;
    if (!conf || !*conf || !m_configuration->getSetupFromID(conf, setup) || setup.sections <= 0) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
    }

    ACSErr::Completion_var completion;
    try {
        m_receiverRef = m_receiversBoss->actualSetup();
        if (CORBA::is_nil(m_receiverRef.in())) {
            _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
        }
        m_receiver = m_receiverRef->get_sync(completion.out());
        ACSErr::CompletionImpl result(completion.in());
        if (!result.isErrorFree()) {
            _ADD_BACKTRACE(ComponentErrors::CouldntGetAttributeExImpl, impl, result, "CCommandLine::setup()");
            impl.setComponentName("RECEIVERS/Boss");
            impl.setAttributeName("actualSetup");
            throw impl;
        }
    } catch (CORBA::SystemException& ex) {
        _EXCPT(ComponentErrors::CORBAProblemExImpl, impl, "CCommandLine::setup()");
        impl.setName(ex._name());
        impl.setMinor(ex.minor());
        throw impl;
    }
    const std::string receiver(m_receiver.in() ? m_receiver.in() : "");
    if (receiver.empty()) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
    }

    // Configuration changes can invalidate the previous mode even on failure.
    invalidateConfiguration();
    try {
        sendBackendCommand(Command::setReceiverName(receiver));
        sendBackendCommand(Command::setConfiguration(conf));
    } catch (ACSErr::ACSbaseExImpl&) {
        ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
                (LM_ERROR,"SKARAB_INITIALIZATION_FAILED configuration=%s receiver=%s",conf,receiver.c_str()));
        throw;
    }

    m_recstr = receiver.c_str();
    m_freq = 0.0;
    if (receiver == "CHC" || receiver == "CCC" || receiver == "KKC") {
        m_freq = 1.0;
        m_startFreq = receiver == "KKC" ? 1000.0 : 450.0;
    }
    initializeConfiguration(setup);
    setDefaultConfiguration(conf);
    if (m_sectionsNumber <= 0 || m_inputsNumber <= 0) {
        invalidateConfiguration();
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
    }
    m_configuredInputs = m_inputsNumber;
    m_activeSetup = conf;
    m_SkarabInitialized = true;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
            (LM_NOTICE,"SKARAB_INITIALIZED configuration=%s receiver=%s inputs=%ld sections=%ld",
             conf,receiver.c_str(),m_inputsNumber,m_sectionsNumber));
}

void CCommandLine::checkTime()
{
    ACS::Time time;
    getTime(time);
}

void CCommandLine::setTime()  throw (ComponentErrors::TimeoutExImpl,BackendsErrors::ConnectionExImpl,
        ComponentErrors::SocketErrorExImpl,BackendsErrors::NakExImpl,BackendsErrors::MalformedAnswerExImpl,
        BackendsErrors::BackendBusyExImpl)
{
    AUTO_TRACE("CCommandLine::setTime()");
    //int res;
    //WORD len;
    //char sBuff[SENDBUFFERSIZE];
    //char rBuff[RECBUFFERSIZE];
/*    if (getIsBusy()) {
        _EXCPT(BackendsErrors::BackendBusyExImpl,impl,"CCommandLine::setTime()");
        throw impl;
    }*/
    /*len=CProtocol::setBackendTime(sBuff); // get the buffer
    if ((res=sendBuffer(sBuff,len))==SUCCESS) {
        res=receiveBuffer(rBuff,RECBUFFERSIZE);
    }
    if (res>0) { // operation was ok.
        bool sync;
        if (!CProtocol::decodeBackendTime(rBuff,sync)) {
            _THROW_EXCPT(BackendsErrors::MalformedAnswerExImpl,"CCommandLine::setTime()");
            setStatusField(TIME_SYNC);
        } else if (!sync) {
            ACS_LOG(LM_FULL_INFO,"CCommandLine::setTime()",(LM_WARNING,"CLOCK_NOT_SYNCHRONIZED"));
            setStatusField(TIME_SYNC);
        }
        else {
            clearStatusField(TIME_SYNC);
            ACS_LOG(LM_FULL_INFO,"CCommandLine::setTime()",(LM_NOTICE,"TIME_IS_SYNCHRONIZED"));
        }
    }
    else if (res==FAIL) {
        _EXCPT_FROM_ERROR(ComponentErrors::IRALibraryResourceExImpl,dummy,m_Error);
        dummy.setCode(m_Error.getErrorCode());
        dummy.setDescription((const char*)m_Error.getDescription());
        m_Error.Reset();
        _THROW_EXCPT_FROM_EXCPT(ComponentErrors::SocketErrorExImpl,dummy,"CCommandLine::setTime()");
    }
    else if (res==WOULDBLOCK) {
        _THROW_EXCPT(ComponentErrors::TimeoutExImpl,"CCommandLine::setTime()");
    }
    else {
        _THROW_EXCPT(BackendsErrors::ConnectionExImpl,"CCommandLine::setTime()");
    }
    */
}

void CCommandLine::activateCalSwitching(const long& interleave)
{
    AUTO_TRACE("CCommandLine::activateCalSwitching()");
    checkIdle();
    requireInitialized();
    if (!m_calSwitchingEnabled) {
        _EXCPT(ComponentErrors::NotAllowedExImpl,impl,"CCommandLine::activateCalSwitching()");
        throw impl;
    }
    if (interleave>=0) {
        sendBackendCommand(Command::calOn(interleave));
        m_calPeriod=interleave;
        if (m_calPeriod>0) {
            ACS_LOG(LM_FULL_INFO,"CCommandLine::activateCalSwitching()",(LM_NOTICE,"CALIBRATION_DIODE_SWITCHING_ON"));
        }
        else {
            ACS_LOG(LM_FULL_INFO,"CCommandLine::activateCalSwitching()",(LM_NOTICE,"CALIBRATION_DIODE_SWITCHING_OFF"));
        }
    }
}

void CCommandLine::setEnabled(const ACS::longSeq& en)
{
    requireInitialized();
    if (m_backendStatus & (1 << BUSY)) {
        _THROW_EXCPT(BackendsErrors::BackendBusyExImpl, "CCommandLine::setEnabled()");
    }
    if (en.length() != 2) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setEnabled()");
        impl.setReason("enable expects two feed identifiers");
        throw impl;
    }
    const bool kkg = m_recstr.Compare("KKG") == 0;
    const bool all = kkg && en[0] == 7 && en[1] == 7;
    const long maxFeed = kkg ? 6 : 0;
    const long inputs = all ? 14 : (en[0] == en[1] ? 2 : 4);
    if (inputs > m_configuredInputs || (!all &&
        (en[0] < 0 || en[0] > maxFeed || en[1] < 0 || en[1] > maxFeed))) {
        _EXCPT(ComponentErrors::ValueOutofRangeExImpl, impl, "CCommandLine::setEnabled()");
        impl.setValueName("feed");
        throw impl;
    }

    sendBackendCommand(Command::setEnable(en[0], en[1]));
    m_receiverActive = true;
    m_inputsNumber = inputs;
    m_sectionsNumber = m_stokes ? inputs / 2 : inputs;
    m_beams = inputs / 2;
    for (long i = 0; i < inputs; ++i) {
        m_feedNumber[i] = all ? i / 2 : en[i / 2];
    }
    ACS_LOG(LM_FULL_INFO,"CCommandLine::setEnabled()",
            (LM_NOTICE,"SKARAB_FEEDS_ENABLED inputs=%ld",m_inputsNumber));
}

void CCommandLine::setIntegration(const long& integration)
{
    if (integration < MIN_INTEGRATION || integration > MAX_INTEGRATION) {
        _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setIntegration()");
        impl.setValueName("integration");
        impl.setValueLimit(integration < MIN_INTEGRATION ? MIN_INTEGRATION : MAX_INTEGRATION);
        ACS_LOG(LM_FULL_INFO, "CCommandLine::setIntegration()",
                (LM_ERROR, "SKARAB_INVALID_INTEGRATION requested=%ld min=%d max=%d unit=ms",
                 integration, MIN_INTEGRATION, MAX_INTEGRATION));
        throw impl;
    }
    requireInitialized();
    if (m_backendStatus & (1 << BUSY)) {
        _THROW_EXCPT(BackendsErrors::BackendBusyExImpl, "CCommandLine::setIntegration()");
    }
    sendBackendCommand(Command::setIntegration(integration));
    m_integration = integration;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::setIntegration()",(LM_NOTICE,"SKARAB_INTEGRATION_MS=%ld",m_integration));
}

void CCommandLine::getAttenuation(ACS::doubleSeq& att) throw (ComponentErrors::SocketErrorExImpl,
        ComponentErrors::TimeoutExImpl,BackendsErrors::MalformedAnswerExImpl,BackendsErrors::ConnectionExImpl)
{
    AUTO_TRACE("CCommandLine::getAttenuation()");
    att.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        att[i]=m_attenuation[i];
    }
}

void CCommandLine::getAttenuationAttr(ACS::doubleSeq& att) throw (ComponentErrors::SocketErrorExImpl,
        ComponentErrors::TimeoutExImpl,BackendsErrors::MalformedAnswerExImpl,BackendsErrors::ConnectionExImpl)
{
    AUTO_TRACE("CCommandLine::getAttenuation()");
    att.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        att[i]=m_attenuation[i];
    }
}

void CCommandLine::getFrequency(ACS::doubleSeq& freq) const
{
    freq.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        freq[i]=m_frequency[i];
    }
}

void CCommandLine::getFrequencyAttr(ACS::doubleSeq& freq) const
{
    freq.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        freq[i]=m_frequency[i];
    }
}

void CCommandLine::getBackendStatus(DWORD& status)
{
    const auto reply = sendBackendCommand(Command::status());
    m_receiverActive = reply.acquiring;
    const std::string& state = reply.fields[1];
    if (state == "parked" || state == "configuration-required" || state == "unconfigured") {
        invalidateConfiguration();
    }
    // The remote receiver can be active independently of our BulkData job.
    status = m_backendStatus;
    if (m_receiverActive) status |= (1 << BUSY);
    if (state == "error") {
        status |= (1 << DATALINERROR);
        _IRA_LOGFILTER_LOG(LM_ERROR, "CCommandLine::getBackendStatus()", "SKARAB_REPORTED_ERROR");
    }
}

void CCommandLine::getSampleRate(ACS::doubleSeq& sr) const
{
    sr.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        sr[i]=m_sampleRate[i];
    }
}

void CCommandLine::getTsys(ACS::doubleSeq& tsys) const
{
    /*tsys.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        tsys[i]=m_tsys[i];
    }*/
    tsys.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        tsys[i]=m_tsys[i];
    }
}

void CCommandLine::getKCRatio(ACS::doubleSeq& ratio) const
{
    ratio.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        ratio[i]=m_KCratio[i];
    }
}

void CCommandLine::getKelvinCountsRatio(ACS::doubleSeq& kcr) const
{
    kcr.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        kcr[i]=m_KCratio[i];
    }
}

void CCommandLine::getBins(ACS::longSeq& bins) const
{
    bins.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        bins[i]=m_bins[i];
    }
}

void CCommandLine::getPolarization(ACS::longSeq& pol) const
{
    pol.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        if (m_stokes==true)
            pol[i]=2;
        else
            pol[i]=(long)m_polarization[i];
    }
}

void CCommandLine::getFeed(ACS::longSeq& feed) const
{
    feed.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        feed[i]=m_feedNumber[i];
    }
}

void CCommandLine::getFeedAttr(ACS::longSeq& feed) const
{
    feed.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        if (m_stokes == true)
            feed[i]=m_feedNumber[2*i];
        else
            feed[i]=m_feedNumber[i];
    }
}

void CCommandLine::getIFs(ACS::longSeq& ifs) const
{
    ifs.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        ifs[i]=m_ifNumber[i];
    }
}

void CCommandLine::getInputSection(ACS::longSeq& inpSection) const
{
    inpSection.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        inpSection[i]=m_inputSection[i];
    }
}

void CCommandLine::getInputSectionAttr(ACS::longSeq& inpSection) const
{
    long index=0;

    if (m_stokes==true)
        index = m_sectionsNumber;
    else
        index = m_inputsNumber;

    inpSection.length(index);
    for (int i=0;i<index;i++) {
        inpSection[i]=m_inputSection[i];
    }
}

void CCommandLine::getBandWidth(ACS::doubleSeq& bw) throw (ComponentErrors::SocketErrorExImpl,
        ComponentErrors::TimeoutExImpl,BackendsErrors::MalformedAnswerExImpl,BackendsErrors::ConnectionExImpl)
{
    AUTO_TRACE("CCommandLine::getBandWidth()");
    bw.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        bw[i]=m_bandWidth[i];
    }
}

void CCommandLine::getBandWidthAttr(ACS::doubleSeq& bw) const
{
    AUTO_TRACE("CCommandLine::getBandWidthAttr()");

    bw.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        bw[i]=m_bandWidth[i];
    }
}
void CCommandLine::getTime(ACS::Time& tt)
{
    const auto reply = sendBackendCommand(Command::time());
    // Wire time and ACS time are both in 100 ns ticks, with different epochs.
    if (reply.unixTicks > std::numeric_limits<ACS::Time>::max() - ACSTIME2UNIXEPOCHOFFSET) {
        _THROW_EXCPT(BackendsErrors::MalformedAnswerExImpl, "CCommandLine::getTime()");
    }
    tt = reply.unixTicks + ACSTIME2UNIXEPOCHOFFSET;
}

void CCommandLine::fillMainHeader(Backends::TMainHeader& bkd)
{
    bkd.sections=m_sectionsNumber;
    bkd.beams=m_beams;
    //resultingSampleRate(m_integration,m_commonSampleRate,intTime);
    //bkd.integration=intTime;
    bkd.integration=m_integration;
    bkd.sampleSize=m_sampleSize;
    bkd.noData=true;
}

void CCommandLine::fillChannelHeader(Backends::TSectionHeader *chHr,const long& size)
{
    long index=0;
    for (int i=0; i<m_sectionsNumber && index<size; ++i) {
                //printf("i = %d\n", i);
        //if (m_enabled[i]) {
        //    if (index<size) {
                chHr[index].id=i;
                chHr[index].bins=m_bins[i];
                chHr[index].bandWidth=m_bandWidth[i];
                //m_frequency[i]=m_frequency[i]-m_bandWidth[i]/2.; // TBC !!
                chHr[index].frequency=m_frequency[i];
                chHr[index].attenuation[0]=m_attenuation[i];
                chHr[index].attenuation[1]=m_attenuation[i];
                chHr[index].sampleRate=m_sampleRate[i];
                if (m_stokes==true) {
                    chHr[index].inputs=2;
                    chHr[index].feed=m_feedNumber[2*i];
                    chHr[index].polarization=m_polarization[2*i];
                    chHr[index].IF[0]=0;
                    chHr[index].IF[1]=1;
                }
                else {
                    chHr[index].inputs=1;
                    chHr[index].feed=m_feedNumber[i];
                    chHr[index].polarization=m_polarization[i];
                    chHr[index].IF[0]=m_ifNumber[i];
                }
                //printf("feed = %d\n", chHr[index].feed);
                //printf("pol = %d\n", m_polarization[i]);
                index++;
        //    }
        //}
    }
}

void CCommandLine::saveTsys(const ACS::doubleSeq& tsys,const ACS::doubleSeq& ratio)
{
    /*if (tsys.length()==(unsigned)m_sectionsNumber) {
        for (int i=0;i<m_sectionsNumber;i++) {
            m_tsys[i]=tsys[i];
        }
    }
    if (ratio.length()==(unsigned)m_sectionsNumber) {
        for (int i=0;i<m_sectionsNumber;i++) {
            m_KCratio[i]=ratio[i];
        }
        ACS_LOG(LM_FULL_INFO,"CCommandLine::saveTsys()",(LM_NOTICE,"KELVIN_COUNTS_CONVERSION_FACTOR_SET"));
    }*/
    if (tsys.length()==(unsigned)m_inputsNumber) {
        for (int i=0;i<m_inputsNumber;i++) {
            m_tsys[i]=tsys[i];
        }
        ACS_LOG(LM_FULL_INFO,"CCommandLine::saveTsys()",(LM_NOTICE,"TSYS_SET"));
    }
    if (ratio.length()==(unsigned)m_inputsNumber) {
        for (int i=0;i<m_inputsNumber;i++) {
            m_KCratio[i]=ratio[i];
        }
        ACS_LOG(LM_FULL_INFO,"CCommandLine::saveTsys()",(LM_NOTICE,"KELVIN_COUNTS_CONVERSION_FACTOR_SET"));
    }
}

bool CCommandLine::resultingSampleRate(const long& integration,const double& sr,long& result)
{
    bool res=false;
    long accumulations;
    double temp;
    temp=(double)integration*1000.0*sr;
    accumulations=(long)round(temp);
    if (accumulations<1) accumulations=1;
    if (((temp-accumulations)>0.0) || ((temp-accumulations)<0.0)) {
        res=true;
    }
    result=(long)round((accumulations/(sr*1000)));
    return res;
}

void CCommandLine::invalidateConfiguration()
{
    m_SkarabInitialized = false;
    m_activeSetup.clear();
    m_verifySetup = false;
    m_sectionsNumber = m_inputsNumber = m_configuredInputs = m_beams = 0;
    m_integration = 0;
    m_stokes = false;
}

void CCommandLine::checkIdle()
{
    if (m_receiverActive && !(m_backendStatus & (1 << BUSY))) {
        DWORD status;
        getBackendStatus(status);
    }
    if (getIsBusy()) {
        _THROW_EXCPT(BackendsErrors::BackendBusyExImpl, "CCommandLine::checkIdle()");
    }
}

void CCommandLine::requireInitialized()
{
    if (m_SkarabInitialized && m_verifySetup) {
        const auto config = sendBackendCommand(Command::getConfiguration());
        DWORD status;
        getBackendStatus(status);
        if (config.fields[0] != m_activeSetup || (status & (1 << DATALINERROR))) {
            invalidateConfiguration();
        }
        m_verifySetup = false;
    }
    if (!m_SkarabInitialized || m_inputsNumber <= 0) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::requireInitialized()");
    }
}

void CCommandLine::reportCommandError(const char* routine, const std::string& command, const SkarabControl::Error& error)
{
    if (!m_channel.connected()) {
        setStatusField(CMDLINERROR);
        m_verifySetup = m_SkarabInitialized;
    }
    const std::string reason = "SKARAB command=" + command + " reason=" + error.what();
    _IRA_LOGFILTER_LOG(LM_ERROR, routine, reason.c_str());
    _EXCPT(BackendsErrors::BackendFailExImpl, cause, routine);
    cause.setReason(reason.c_str());
    // Preserve the command and the complete reason in the ACS exception chain.
    switch (error.kind) {
    case SkarabControl::Error::Connection: {
        _THROW_EXCPT_FROM_EXCPT(BackendsErrors::ConnectionExImpl, cause, routine);
    }
    case SkarabControl::Error::Timeout: {
        _THROW_EXCPT_FROM_EXCPT(ComponentErrors::TimeoutExImpl, cause, routine);
    }
    case SkarabControl::Error::Socket: {
        _THROW_EXCPT_FROM_EXCPT(ComponentErrors::SocketErrorExImpl, cause, routine);
    }
    case SkarabControl::Error::Malformed: {
        _THROW_EXCPT_FROM_EXCPT(BackendsErrors::MalformedAnswerExImpl, cause, routine);
    }
    case SkarabControl::Error::Mismatch: {
        _THROW_EXCPT_FROM_EXCPT(BackendsErrors::ReplyNotValidExImpl, cause, routine);
    }
    case SkarabControl::Error::BadRequest:
    case SkarabControl::Error::Rejected:
        throw cause;
    }
    throw cause;
}

void CCommandLine::openChannel()
{
    if (!m_configuration) {
        _THROW_EXCPT(BackendsErrors::ConnectionExImpl, "CCommandLine::openChannel()");
    }
    try {
        m_channel.open((const char*)m_configuration->getAddress(), m_configuration->getPort(),
                       m_configuration->getConnectTimeout(), m_configuration->getCommandLineTimeout());
    } catch (const SkarabControl::Error& ex) {
        reportCommandError("CCommandLine::openChannel()", "connect/version", ex);
    }
    clearStatusField(CMDLINERROR);
}

SkarabControl::Reply CCommandLine::sendBackendCommand(Message request)
{
    if (!m_channel.connected()) {
        openChannel();
        m_reiniting = true;
        ACS_LOG(LM_FULL_INFO,"CCommandLine::sendBackendCommand()",(LM_NOTICE,"SKARAB_SOCKET_RECONNECTED"));
    }
    try {
        return m_channel.exchange(request, m_configuration->getCommandLineTimeout(), m_inputsNumber);
    } catch (const SkarabControl::Error& ex) {
        reportCommandError("CCommandLine::sendBackendCommand()", request.get_name(), ex);
    }
}

char* CCommandLine::getConfiguration()
{
    return CORBA::string_dup(sendBackendCommand(Command::getConfiguration()).fields[0].c_str());
}

char* CCommandLine::getCommProtVersion()
{
    return CORBA::string_dup(sendBackendCommand(Command::version()).fields[0].c_str());
}

void CCommandLine::initializeConfiguration(const CConfiguration::TBackendSetup& setup)
{
    int i;
    m_sectionsNumber=setup.sections;
    for (WORD k=0;k<MAX_BOARDS_NUMBER;k++) {
        //m_defaultInput[k]=setup.inputPort[k];
        m_sections[k]=-1;
    }
    m_defaultInputSize=setup.inputPorts; // this should be 1 or the number of installed boards
    m_beams=setup.beams;
    m_calSwitchingEnabled=setup.calSwitchEnabled;
    for (i=0;i<m_sectionsNumber;i++) {
        m_boards[i]=setup.section_boards[i];
        m_sections[m_boards[i]]=i;
        //m_input[i]=m_defaultInput[m_boards[i]];
        m_polarization[i]=setup.polarizations[i];
        //printf ("m_polarization = %d\n", m_polarization[i]);
        m_ifNumber[i]=setup.ifs[i];
        m_feedNumber[i]=setup.feed[i];
        m_inputSection[i]=i; // input 0 belongs to section 0 and so on.....
        m_attenuation[i]=setup.attenuation;
        m_bandWidth[i]=setup.bandWidth;
        m_bins[i]=setup.bins;
    }

    // Common configurations.......
    m_integration=DEFAULT_INTEGRATION;  // integration if by default zero...that means the 1/samplerate is the real integration time
    m_currentSampleRate=m_integration;  // this is given in milliseconds as sample period
    m_sampleSize=SAMPLESIZE;
    m_commonSampleRate=DEFAULT_SAMPLE_RATE;
    m_calPeriod=DEFAULT_DIODE_SWITCH_PERIOD;
    for (i=0;i<m_sectionsNumber;i++) {
        //m_sampleRate[i]=DEFAULT_SAMPLE_RATE;
        m_sampleRate[i]=2*m_bandWidth[i];
        //if (m_bandWidth[i] == 1400.0)
        if (m_freq == 0.0) //m_bandWidth[i] == 1400.0)
            m_frequency[i] = 0.0;
        else
            //m_frequency[i]=STARTFREQUENCY-m_bandWidth[i]/2.;
            m_frequency[i]=m_startFreq-m_bandWidth[i]/2.;
        //m_bins[i]=BINSNUMBER;
        m_enabled[i]=true;
        m_tsys[i]=0.0;
        m_KCratio[i]=1.0;
        m_tpiZero[i]=0.0;
    }
}
