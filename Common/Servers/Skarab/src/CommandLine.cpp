// $Id: CommandLine.cpp,v 1.3 2011-05-12 14:14:31 c.migoni Exp $

#include <LogFilter.h>
#include "CommandLine.h"
#include <Definitions.h>
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cctype>

_IRA_LOGFILTER_IMPORT;

CCommandLine::CCommandLine(ContainerServices *service) : m_services(service)
{
    m_configuration = NULL;
    m_sectionsNumber = m_inputsNumber = m_beams = 0;
    m_stokes = m_SkarabInitialized = m_calSwitchingEnabled = false;
    m_TsysRange_freq = m_TsysRange_bw = 0.0;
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
    m_state.transfer = Transfer::Idle;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::stopDataAcquisition()",(LM_NOTICE,"TRANSFER_JOB_STOPPED"));
}

void CCommandLine::setPointingSampling(bool sampling)
{
    if (m_state.transferring())
        m_state.transfer = sampling ? Transfer::Sampling : Transfer::Suspended;
}

void CCommandLine::requireIdleTransfer() const
{
    if (m_state.transferring()) {
        _THROW_EXCPT(BackendsErrors::BackendBusyExImpl, "CCommandLine::requireIdleTransfer()");
    }
}

void CCommandLine::requireSuspended() const
{
    if (m_state.transfer != Transfer::Suspended) {
        _EXCPT(ComponentErrors::NotAllowedExImpl, impl, "CCommandLine::requireSuspended()");
        impl.setReason("Prepare a suspended SKARAB transfer before starting a subscan");
        throw impl;
    }
}

void CCommandLine::finishPointing()
{
    m_state.transfer = Transfer::Idle;
}

void CCommandLine::endSchedule()
{
    try {
        sendBackendCommand(Command::endSchedule());
    } catch (...) {
        // The frontend may already have cleared its feeds while draining the merger.
        if (m_state.enabledSession) m_state.selectionUnknown = true;
        throw;
    }
    m_state.ended();
    m_stopConfirmed = true;
    if (m_SkarabInitialized) selectInputs({7, 7});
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


void CCommandLine::startDataAcquisition()
{
    requireIdleTransfer();
    // A prepared header alone does not require a remote stop.
    m_stopConfirmed = true;
    m_state.transfer = Transfer::Suspended;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::startDataAcquisition()",(LM_NOTICE,"SKARAB_TRANSFER_PREPARED"));
}

ACS::Time CCommandLine::resumeDataAcquisition(const ACS::Time& startT)
{
    requireSuspended();
    requireInitialized();
    // External receiver startup is acknowledged by set-enable. No BulkData
    // latency epoch is supplied for this NO_DATA transfer.
    const ACS::Time expectedTime = startT ? startT : IRA::CIRATools::getACSTime();
    if (!m_stopConfirmed) {
        _EXCPT(ComponentErrors::NotAllowedExImpl, impl, "CCommandLine::resumeDataAcquisition()");
        impl.setReason("Previous start outcome unknown. Stop the transfer before resuming");
        throw impl;
    }
    m_stopConfirmed = false; // A lost start reply still requires a stop.
    try {
        sendBackendCommand(Command::start());
    } catch (...) {
        // A complete rejection is distinct from a lost acknowledgement.
        m_stopConfirmed = m_channel.connected();
        throw;
    }
    m_state.transfer = Transfer::Sampling;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::resumeDataAcquisition()",(LM_NOTICE,"TRANSFER_JOB_RESUMED"));
    return expectedTime;
}

void CCommandLine::suspendDataAcquisition()
{
    AUTO_TRACE("CCommandLine::suspendDataAcquisition()");
    stopSubscan();
    if (m_state.transferring()) m_state.transfer = Transfer::Suspended;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::suspendDataAcquisition()",(LM_NOTICE,"TRANSFER_JOB_SUSPENDED"));
}

// Take one snapshot per setup. Sampling and FITS headers use the local cache.
// A receiver can expose fewer TotalPower inputs than the SKARAB catalog.
void CCommandLine::loadAttenuations()
{
    long matched = 0;
    try {
        ACS::doubleSeq_var freq, bandwidth;
        ACS::longSeq_var feeds, ifs;
        const long count = m_totalPower->getInputs(freq.out(), bandwidth.out(), feeds.out(), ifs.out());
        ACS::ROdoubleSeq_var property = m_totalPower->attenuation();
        if (count > 0 && !CORBA::is_nil(property.in())) {
            ACSErr::Completion_var completion;
            ACS::doubleSeq_var levels = property->get_sync(completion.out());
            ACSErr::CompletionImpl result(completion.in());
            if (result.isErrorFree() && levels->length() == static_cast<unsigned long>(count)) {
                for (long i = 0; i < m_configuredInputs; ++i) {
                    const long channel = SkarabControl::totalPowerInput(count, feeds.in(), ifs.in(),
                                                                       m_feedNumber[i], m_ifNumber[i]);
                    if (channel >= 0 && levels[channel] >= MIN_ATTENUATION && levels[channel] <= MAX_ATTENUATION) {
                        m_attenuation[attenuationIndex(i)] = levels[channel];
                        ++matched;
                    }
                }
            }
        }
    } catch (CORBA::Exception& ex) {
        ACS_LOG(LM_FULL_INFO, "CCommandLine::loadAttenuations()",
                (LM_WARNING, "SKARAB_TP_READ_FAILED exception=%s", ex._name()));
    }
    if (matched < m_configuredInputs) {
        ACS_LOG(LM_FULL_INFO, "CCommandLine::loadAttenuations()",
                (LM_WARNING, "SKARAB_ATTENUATION_CDB_FALLBACK matched=%ld configured=%ld",
                 matched, m_configuredInputs));
    }
}

void CCommandLine::setAttenuation(const long&inputId, const double& attenuation)
{
    AUTO_TRACE("CCommandLine::setAttenuation()");
    requireInitialized();
    if (inputId < 0 || inputId >= m_inputsNumber) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl,impl,"CCommandLine::setAttenuation()");
        impl.setReason("the input identifier is out of range");
        throw impl;
    }
    if (!std::isfinite(attenuation)) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setAttenuation()");
        impl.setReason("attenuation must be finite");
        throw impl;
    }
    if (attenuation < 0) return; // Keep the previous value.
    requireIdleTransfer();
    if (attenuation < MIN_ATTENUATION || attenuation > MAX_ATTENUATION) {
        _EXCPT(ComponentErrors::ValueOutofRangeExImpl, impl, "CCommandLine::setAttenuation()");
        impl.setValueName("attenuation");
        impl.setValueLimit(attenuation < MIN_ATTENUATION ? MIN_ATTENUATION : MAX_ATTENUATION);
        throw impl;
    }
    const long feed = m_feedNumber[inputId];
    const long ifNumber = m_ifNumber[inputId];
    // The TotalPower protocol encodes attenuation as integer dB.
    const double applied = std::trunc(attenuation);
    long channel = -1;
    try {
        ACS::doubleSeq_var freq, bandwidth;
        ACS::longSeq_var feeds, ifs;
        const long count = m_totalPower->getInputs(freq.out(), bandwidth.out(), feeds.out(), ifs.out());
        channel = SkarabControl::totalPowerInput(count, feeds.in(), ifs.in(), feed, ifNumber);
        if (channel < 0) {
            ACS_LOG(LM_FULL_INFO, "CCommandLine::setAttenuation()",
                    (LM_ERROR, "SKARAB_INVALID_TP_MAPPING input=%ld feed=%ld IF=%ld",
                     inputId, feed, ifNumber));
            _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setAttenuation()");
            impl.setReason("Missing or ambiguous TotalPower input for SKARAB feed and IF");
            throw impl;
        }
        m_totalPower->setAttenuation(channel, applied);
    } catch (ComponentErrors::ComponentErrorsEx& ex) {
        _ADD_BACKTRACE(ComponentErrors::OperationErrorExImpl, impl, ex, "CCommandLine::setAttenuation()");
        impl.setReason(channel < 0 ? "Could not read the TotalPower input mapping" :
                                    "TotalPower rejected the SKARAB attenuation");
        throw impl;
    } catch (BackendsErrors::BackendsErrorsEx& ex) {
        _ADD_BACKTRACE(ComponentErrors::OperationErrorExImpl, impl, ex, "CCommandLine::setAttenuation()");
        impl.setReason(channel < 0 ? "Could not read the TotalPower input mapping" :
                                    "TotalPower rejected the SKARAB attenuation");
        throw impl;
    } catch (CORBA::SystemException& ex) {
        _EXCPT(ComponentErrors::CORBAProblemExImpl, impl, "CCommandLine::setAttenuation()");
        impl.setName(ex._name());
        impl.setMinor(ex.minor());
        throw impl;
    }
    m_attenuation[attenuationIndex(inputId)] = applied;
    ACS_LOG(LM_FULL_INFO, "CCommandLine::setAttenuation()",
            (LM_NOTICE, "TOTALPOWER_ATTENUATION input=%ld feed=%ld IF=%ld channel=%ld requested=%lf dB=%lf",
             inputId, feed, ifNumber, channel, attenuation, applied));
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
    const long first = firstInput(inputId);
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
        newBW=m_bandWidth[first];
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
        newFreq = m_frequency[first];

    if (feed >= 0) { // the user ask for a new value
        if (feed != 0) { // BUT for the moment is it possible to use ONLY feed 0
            _EXCPT(ComponentErrors::ValueOutofRangeExImpl,impl,"CCommandLine::setConfiguration()");
            impl.setValueName("feed");
            throw impl;
        }
        newFeed = feed;
    }
    else
        newFeed = m_feedNumber[first];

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
    m_frequency[first] = newFreq;
    m_bandWidth[first] = newBW;
    if (m_stokes) {
        m_frequency[first + 1] = newFreq;
        m_bandWidth[first + 1] = newBW;
        m_feedNumber[first + 1] = newFeed;
    }
    m_feedNumber[first] = newFeed;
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
    bool stokes = false;
    if (!conf || !SkarabControl::standardLayout(conf, stokes) ||
        !m_configuration->getSetupFromID(conf, setup) ||
        setup.sections <= 0 || setup.sections > MAX_SECTION_NUMBER || setup.sections % 2) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
    }

    // A board always contributes a pair of ADC inputs, also in Full Stokes.
    // Reject incompatible metadata before the first hardware command.
    for (long i = 0; i < setup.sections; ++i) {
        const auto expected = stokes ? Backends::BKND_FULL_STOKES :
                              (i % 2 ? Backends::BKND_RCP : Backends::BKND_LCP);
        if (setup.feed[i] != i / 2 || setup.ifs[i] != i % 2 ||
            setup.polarizations[i] != expected) {
            ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
                    (LM_ERROR,"SKARAB_INVALID_CDB_LAYOUT configuration=%s input=%ld",conf,i));
            _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
        }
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
    std::string receiver(m_receiver.in() ? m_receiver.in() : "");
    for (char& c : receiver) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    double start, sampleRate;
    if (receiver.empty() || !SkarabControl::spectralWindow(receiver, setup.bandWidth, start, sampleRate)) {
        ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
                (LM_ERROR,"SKARAB_UNKNOWN_IF configuration=%s receiver=%s",conf,receiver.c_str()));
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
    initializeConfiguration(setup, start, sampleRate);
    m_stokes = stokes;
    m_configuredInputs = setup.sections;
    loadAttenuations();
    selectInputs({7, 7});
    m_activeSetup = conf;
    m_state.dataError = false;
    m_SkarabInitialized = true;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
            (LM_NOTICE,"SKARAB_INITIALIZED configuration=%s receiver=%s inputs=%ld sections=%ld",
             conf,receiver.c_str(),m_inputsNumber,m_sectionsNumber));
}

void CCommandLine::checkTime()
{
    // Do not hold the secure area for the long FPGA programming timeout.
    refreshStatus(true, 1000000UL);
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
    requireInitialized(true);
    requireIdleTransfer();
    if (en.length() != 2) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setEnabled()");
        impl.setReason("enable expects two feed identifiers");
        throw impl;
    }
    const SkarabControl::FeedSelection selection{en[0], en[1]};
    if (!selection.valid(m_configuredInputs, m_recstr.Compare("KKG") == 0)) {
        _EXCPT(ComponentErrors::ValueOutofRangeExImpl, impl, "CCommandLine::setEnabled()");
        impl.setValueName("feed");
        throw impl;
    }

    try {
        sendBackendCommand(Command::setEnable(en[0], en[1]));
    } catch (...) {
        // A failed receiver startup may have torn down the previous selection.
        // A subsequent successful enable or end-schedule establishes the mapping.
        if (m_state.enabledSession || !m_channel.connected()) m_state.selectionUnknown = true;
        throw;
    }
    m_state.enabled();
    selectInputs(selection);
    ACS_LOG(LM_FULL_INFO,"CCommandLine::setEnabled()",
            (LM_NOTICE,"SKARAB_FEEDS_ENABLED first=%ld second=%ld inputs=%ld",
             static_cast<long>(en[0]),static_cast<long>(en[1]),m_inputsNumber));
}

void CCommandLine::selectInputs(SkarabControl::FeedSelection selection)
{
    const long inputs = selection.inputs(m_configuredInputs);
    m_inputsNumber = inputs;
    m_sectionsNumber = m_stokes ? inputs / 2 : inputs;
    m_beams = inputs / 2;
    for (long i = 0; i < inputs; ++i) {
        // set-enable preserves the requested order, IF0 then IF1 per feed.
        // end-schedule and 7,7 restore all boards in ascending order.
        const long feed = selection.feed(i);
        if (m_feedNumber[i] != feed) {
            m_tsys[i] = m_tpiZero[i] = 0.0;
            m_KCratio[i] = 1.0;
        }
        m_feedNumber[i] = feed;
        m_ifNumber[i] = i % 2;
        m_inputSection[i] = selection.section(i, m_stokes);
    }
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
    requireIdleTransfer();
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
        att[i]=m_attenuation[attenuationIndex(i)];
    }
}

void CCommandLine::getAttenuationAttr(ACS::doubleSeq& att) throw (ComponentErrors::SocketErrorExImpl,
        ComponentErrors::TimeoutExImpl,BackendsErrors::MalformedAnswerExImpl,BackendsErrors::ConnectionExImpl)
{
    getAttenuation(att);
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
        freq[i]=m_frequency[firstInput(i)];
    }
}

void CCommandLine::getBackendStatus(DWORD& status)
{
    refreshStatus(m_verifySetup);
    status = m_state.pattern();
}

void CCommandLine::refreshStatus(bool verify, unsigned long limitUs)
{
    const ACS::Time before = IRA::CIRATools::getACSTime();
    const auto reply = sendBackendCommand(Command::status(), limitUs);
    const ACS::Time after = IRA::CIRATools::getACSTime();
    const bool clockError = m_state.clockError;
    m_state.observeClock(before, toAcsTime(reply), after, m_configuration->getTimeTollerance());
    if (m_state.clockError && !clockError) {
        _IRA_LOGFILTER_LOG(LM_WARNING, "CCommandLine::refreshStatus()", "SKARAB_CLOCK_NOT_SYNCHRONIZED");
    }
    const std::string& state = reply.fields[1];
    if (state != m_frontendState || reply.acquiring != m_state.acquiring) {
        ACS_LOG(LM_FULL_INFO, "CCommandLine::refreshStatus()",
                (LM_INFO, "SKARAB_FRONTEND state=%s acquiring=%d", state.c_str(), int(reply.acquiring)));
        m_frontendState = state;
    }
    if (!m_state.observeFrontend(state, reply.acquiring)) {
        invalidateConfiguration();
    }
    if (m_state.dataError) {
        _IRA_LOGFILTER_LOG(LM_ERROR, "CCommandLine::refreshStatus()", "SKARAB_REPORTED_ERROR");
    }
    if (verify && m_SkarabInitialized) {
        m_verifySetup = true;
        const auto config = sendBackendCommand(Command::getConfiguration(), limitUs);
        if (config.fields[0] != m_activeSetup || m_state.dataError) {
            ACS_LOG(LM_FULL_INFO, "CCommandLine::refreshStatus()",
                    (LM_ERROR, "SKARAB_CONFIGURATION_INVALID expected=%s reported=%s state=%s",
                     m_activeSetup.c_str(), config.fields[0].c_str(), state.c_str()));
            invalidateConfiguration();
        }
        m_verifySetup = false;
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
    getKelvinCountsRatio(ratio);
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
        bw[i]=m_bandWidth[firstInput(i)];
    }
}
void CCommandLine::getTime(ACS::Time& tt)
{
    tt = toAcsTime(sendBackendCommand(Command::time()));
}

ACS::Time CCommandLine::toAcsTime(const SkarabControl::Reply& reply) const
{
    if (!SkarabControl::validUnixTime(reply.unixTicks, ACSTIME2UNIXEPOCHOFFSET)) {
        _THROW_EXCPT(BackendsErrors::MalformedAnswerExImpl, "CCommandLine::toAcsTime()");
    }
    return reply.unixTicks + ACSTIME2UNIXEPOCHOFFSET;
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
    for (long i = 0; i < m_sectionsNumber && i < size; ++i) {
        const long first = firstInput(i);
        Backends::TSectionHeader& section = chHr[i];
        section.id = i;
        section.bins = m_bins[i];
        section.bandWidth = m_bandWidth[first];
        section.frequency = m_frequency[first];
        section.sampleRate = m_sampleRate[i];
        section.inputs = m_stokes ? 2 : 1;
        section.feed = m_feedNumber[first];
        section.polarization = m_stokes ? Backends::BKND_FULL_STOKES : m_polarization[i];
        section.IF[0] = m_ifNumber[first];
        section.attenuation[0] = m_attenuation[attenuationIndex(first)];
        section.IF[1] = m_stokes ? m_ifNumber[first + 1] : 0;
        section.attenuation[1] = m_stokes ? m_attenuation[attenuationIndex(first + 1)] : 0.0;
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
    m_state.enabledSession = false;
    m_state.selectionUnknown = false;
    m_verifySetup = false;
    m_sectionsNumber = m_inputsNumber = m_configuredInputs = m_beams = 0;
    m_integration = 0;
    m_stokes = false;
}

void CCommandLine::checkIdle()
{
    if ((m_state.acquiring || m_state.enabledSession || m_state.selectionUnknown) && !m_state.transferring()) {
        DWORD status;
        getBackendStatus(status);
    }
    if (getIsBusy() || (m_state.enabledSession && m_frontendState != "ok")) {
        _THROW_EXCPT(BackendsErrors::BackendBusyExImpl, "CCommandLine::checkIdle()");
    }
}

void CCommandLine::requireInitialized(bool allowReselection)
{
    if (m_SkarabInitialized && m_verifySetup) refreshStatus(true);
    if (m_state.selectionUnknown && !allowReselection) {
        _EXCPT(ComponentErrors::NotAllowedExImpl, impl, "CCommandLine::requireInitialized()");
        impl.setReason("SKARAB feed selection unknown. Repeat enable or complete end-schedule");
        throw impl;
    }
    if (!m_SkarabInitialized || m_inputsNumber <= 0) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::requireInitialized()");
    }
}

void CCommandLine::reportCommandError(const char* routine, const std::string& command, const SkarabControl::Error& error)
{
    if (!m_channel.connected()) {
        m_state.commandError = true;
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

void CCommandLine::openChannel(unsigned long limitUs)
{
    if (!m_configuration) {
        _THROW_EXCPT(BackendsErrors::ConnectionExImpl, "CCommandLine::openChannel()");
    }
    const unsigned long connect = m_configuration->getConnectTimeout();
    const unsigned long greeting = m_configuration->getCommandLineTimeout();
    try {
        m_channel.open((const char*)m_configuration->getAddress(), m_configuration->getPort(),
                       limitUs ? std::min(connect, limitUs) : connect,
                       limitUs ? std::min(greeting, limitUs) : greeting);
    } catch (const SkarabControl::Error& ex) {
        reportCommandError("CCommandLine::openChannel()", "connect/version", ex);
    }
    m_state.commandError = false;
}

SkarabControl::Reply CCommandLine::sendBackendCommand(Message request, unsigned long limitUs)
{
    if (!m_channel.connected()) {
        openChannel(limitUs);
        ACS_LOG(LM_FULL_INFO,"CCommandLine::sendBackendCommand()",(LM_NOTICE,"SKARAB_SOCKET_RECONNECTED"));
    }
    try {
        const unsigned long timeout = m_configuration->getCommandLineTimeout();
        return m_channel.exchange(request, limitUs ? std::min(timeout, limitUs) : timeout, m_inputsNumber);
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

void CCommandLine::initializeConfiguration(const CConfiguration::TBackendSetup& setup,
                                           double start, double sampleRate)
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
    m_commonSampleRate=sampleRate;
    m_calPeriod=DEFAULT_DIODE_SWITCH_PERIOD;
    for (i=0;i<m_sectionsNumber;i++) {
        m_sampleRate[i]=sampleRate;
        m_frequency[i]=start;
        m_enabled[i]=true;
        m_tsys[i]=0.0;
        m_KCratio[i]=1.0;
        m_tpiZero[i]=0.0;
    }
}
