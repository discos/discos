// $Id: SkarabImpl.cpp,v 1.1 2011-03-14 14:15:07 c.migoni Exp $

#include "SkarabImpl.h"
#include <memory>
#include <Definitions.h>
#include <ComponentErrors.h>
#include <LogFilter.h>
#include "Common.h"
#include "DevIOAttenuation.h"
#include "DevIOBandWidth.h"
#include "DevIOTime.h"
#include "DevIOFrequency.h"
#include "DevIOPolarization.h"
#include "DevIOInputsNumber.h"
#include "DevIOSampleRate.h"
#include "DevIOBins.h"
#include "DevIOIntegration.h"
#include "DevIOStatus.h"
#include "DevIOBusy.h"
#include "DevIOFeed.h"
#include "DevIOTsys.h"
#include "DevIOInputSection.h"
#include "DevIOSectionsNumber.h"
#include "SenderThread.h"

static const char *rcsId="@(#) $Id: SkarabImpl.cpp,v 1.1 2011-03-14 14:15:07 c.migoni Exp $";
static void *use_rcsId = ((void)&use_rcsId,(void *) &rcsId);

using namespace SimpleParser;

_IRA_LOGFILTER_DECLARE;

SkarabImpl::SkarabImpl(const ACE_CString &CompName,maci::ContainerServices *containerServices) :
    BulkDataSenderDefaultImpl(CompName,containerServices),
    m_ptime(this),
    m_pbackendName(this),
    m_pbandWidth(this),
    m_pfrequency(this),
    m_psampleRate(this),
    m_pattenuation(this),
    m_ppolarization(this),
    m_pbins(this),
    m_pinputsNumber(this),
    m_pintegration(this),
    m_pstatus(this),
    m_pbusy(this),
    m_pfeed(this),
    m_ptsys(this),
    m_psectionsNumber(this),
    m_pinputSection(this)
{
    AUTO_TRACE("SkarabImpl::SkarabImpl");
    m_initialized=false;
    m_commandLine=NULL;
    m_parser=NULL;
    m_pointingRecorder=false;
    m_senderThread=NULL;
    m_controlThread=NULL;
}

SkarabImpl::~SkarabImpl()
{
    AUTO_TRACE("SkarabImpl::~SkarabImpl()");
    // Also release resources after a partial initialization.
    deleteAll();
}

void SkarabImpl::initialize() throw (ACSErr::ACSbaseExImpl)
{
    CSenderThread::TSenderParameter threadPar;
    CCommandLine* line;
    AUTO_TRACE("SkarabImpl::initialize()");
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::initialize()",(LM_INFO,"COMPSTATE_INITIALIZING"));
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::initialize()",(LM_INFO,"READING_CONFIGURATION"));
    m_configuration.init(getContainerServices());
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::initialize()",(LM_INFO,"CONFIGURATION_OK"));
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::initialize()",(LM_INFO,"INITIALIIZING_COMMUNICATION_LINES"));
    _IRA_LOGFILTER_ACTIVATE(m_configuration.getRepetitionCacheTime(),m_configuration.getRepetitionExpireTime());
    // From here deleteAll() also handles partial initialization.
    m_initialized=true;
    try {
        std::unique_ptr<CCommandLine> pending(new CCommandLine(getContainerServices()));
        m_commandLine=new CSecureArea<CCommandLine>(pending.get());
        line=pending.release();
    }
    catch (std::bad_alloc& ex) {
        _EXCPT(ComponentErrors::MemoryAllocationExImpl,dummy,"SkarabImpl::initialize()");
        throw dummy;
    }
    try {
        m_ptime=new ROuLongLong(getContainerServices()->getName()+":time",getComponent(),
                new DevIOTime(m_commandLine),true);
        m_pbackendName=new ROstring(getContainerServices()->getName()+":backendName",getComponent());
        m_pbandWidth=new ROdoubleSeq(getContainerServices()->getName()+":bandWidth",getComponent(),
                new DevIOBandWidth(m_commandLine),true);
        m_pfrequency=new ROdoubleSeq(getContainerServices()->getName()+":frequency",getComponent(),
                new DevIOFrequency(m_commandLine),true);
        m_psampleRate=new ROdoubleSeq(getContainerServices()->getName()+":sampleRate",getComponent(),
                new DevIOSampleRate(m_commandLine),true);
        m_pattenuation=new ROdoubleSeq(getContainerServices()->getName()+":attenuation",getComponent(),
                new DevIOAttenuation(m_commandLine),true);
        m_ppolarization=new ROlongSeq(getContainerServices()->getName()+":polarization",getComponent(),
                new DevIOPolarization(m_commandLine),true);
        m_pinputsNumber=new ROlong(getContainerServices()->getName()+":inputsNumber",getComponent(),
                new DevIOInputsNumber(m_commandLine),true);
        m_pbins=new ROlongSeq(getContainerServices()->getName()+":bins",getComponent(),
                new DevIOBins(m_commandLine),true);
        m_pintegration=new ROlong(getContainerServices()->getName()+":integration",getComponent(),
                new DevIOIntegration(m_commandLine),false);
        m_pstatus=new ROpattern(getContainerServices()->getName()+":status",getComponent(),
                new DevIOStatus(m_commandLine),true);
        m_pbusy=new ROEnumImpl<ACS_ENUM_T(Management::TBoolean),POA_Management::ROTBoolean>
          (getContainerServices()->getName()+":busy",getComponent(), new DevIOBusy(m_commandLine),true);
        m_pfeed=new ROlongSeq(getContainerServices()->getName()+":feed",getComponent(),new DevIOFeed(m_commandLine),true);
        m_ptsys=new ROdoubleSeq(getContainerServices()->getName()+":systemTemperature",getComponent(),new DevIOTsys(m_commandLine),true);
        m_psectionsNumber=new ROlong(getContainerServices()->getName()+":sectionsNumber",getComponent(),
                new DevIOSectionsNumber(m_commandLine),true);
        m_pinputSection=new ROlongSeq(getContainerServices()->getName()+":inputSection",getComponent(),new DevIOInputSection(m_commandLine),true);
        m_parser=new CParser<CCommandLine>(line,10);
    }
    catch (std::bad_alloc& ex) {
        _EXCPT(ComponentErrors::MemoryAllocationExImpl,dummy,"SkarabImpl::initialize()");
        throw dummy;
    }
    // command parser configuration
    m_parser->add("integration",new function1<CCommandLine,non_constant,void_type,I<long_type> >(line,&CCommandLine::setIntegration),1);
    m_parser->add("calSwitch",new function1<CCommandLine,non_constant,void_type,I<long_type> >(line,&CCommandLine::activateCalSwitching),1 );
    m_parser->add("setSection", new function7<CCommandLine,non_constant,void_type,I<long_type>,I<double_type>,I<double_type>,I<long_type>,I<enum_type<PolarizationToString> >,I<double_type>,I<long_type> >
            (line,&CCommandLine::setConfiguration),7 );
    m_parser->add("setAttenuation", new function2<CCommandLine,non_constant,void_type,I<long_type>,I<double_type> >(line,&CCommandLine::setAttenuation),2 );
    m_parser->add("enable",new function1<CCommandLine,non_constant,void_type,I<longSeq_type> >(line,&CCommandLine::setEnabled),1 );
    m_parser->add("getIntegration",new function1<CCommandLine,constant,void_type,O<long_type> >(line,&CCommandLine::getIntegration),0 );
    m_parser->add("getFrequency",new function1<CCommandLine,constant,void_type,O<doubleSeq_type> >(line,&CCommandLine::getFrequency),0 );
    m_parser->add("getSampleRate",new function1<CCommandLine,constant,void_type,O<doubleSeq_type> >(line,&CCommandLine::getSampleRate),0 );
    m_parser->add("getBins",new function1<CCommandLine,constant,void_type,O<longSeq_type> >(line,&CCommandLine::getBins),0 );
    m_parser->add("getPolarization",new function1<CCommandLine,constant,void_type,O<longSeq_type> >(line,&CCommandLine::getPolarization),0 );
    m_parser->add("getBandWidth",new function1<CCommandLine,non_constant,void_type,O<doubleSeq_type> >(line,&CCommandLine::getBandWidth),0 );
    m_parser->add("getAttenuation",new function1<CCommandLine,non_constant,void_type,O<doubleSeq_type> >(line,&CCommandLine::getAttenuation),0 );
    m_parser->add("getTpi",new function1<CCommandLine,non_constant,void_type,O<doubleSeq_type> >(line,&CCommandLine::getTpi),0 );
    m_parser->add("getZero",new function1<CCommandLine,non_constant,void_type,O<doubleSeq_type> >(line,&CCommandLine::getZero),0 );
    m_parser->add("getTime",new function1<CCommandLine,non_constant,void_type,O<time_type> >(line,&CCommandLine::getTime),0 );
    m_parser->add("initialize",new function1<CCommandLine,non_constant,void_type,I<string_type> >(line,&CCommandLine::setup),1 );
    m_parser->add("getRms",new function1<CCommandLine,non_constant,void_type,O<doubleSeq_type> >(line,&CCommandLine::getRms),0 );
    m_parser->add("setTsysRange", new function2<CCommandLine,non_constant,void_type,I<double_type>,I<double_type> >(line,&CCommandLine::setTsysRange),2 );
    m_parser->add("backendPark", new function0<CCommandLine,non_constant, void_type>(line,&CCommandLine::backendPark),0 );
    m_parser->add("freezeCalibration", new function0<CCommandLine,non_constant, void_type>(line,&CCommandLine::freezeCalibration),0 );

    threadPar.sender=this;
    threadPar.configuration=&m_configuration;
    try {
        CSenderThread::TSenderParameter *temp=&threadPar;
        m_senderThread=getContainerServices()->getThreadManager()->create<CSenderThread,CSenderThread::TSenderParameter*> (
                "DATAPUSHER",temp,m_configuration.getSenderResponseTime()*10,m_configuration.getSenderSleepTime()*10);
        m_controlThread=getContainerServices()->getThreadManager()->create<CControlThread,CSecureArea<CCommandLine> * > (
                "SUPERVISOR",m_commandLine,m_configuration.getControlResponseTime()*10,m_configuration.getControlSleepTime()*10);
    }
    catch (acsthreadErrType::acsthreadErrTypeExImpl& ex) {
        _ADD_BACKTRACE(ComponentErrors::ThreadErrorExImpl,_dummy,ex,"SkarabImpl::initialize()");
        throw _dummy;
    }
    catch (...) {
        _THROW_EXCPT(ComponentErrors::UnexpectedExImpl,"SkarabImpl::initialize()");
    }
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::initialize()",(LM_INFO,"COMPSTATE_INITIALIZED"));
}

void SkarabImpl::execute() throw (ACSErr::ACSbaseExImpl)
{
    AUTO_TRACE("SkarabImpl::execute()");
    ACS::Time time;
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::execute()",(LM_INFO,"BACKEND_INITIAL_CONFIGURATION"));
    try {
        m_pbackendName->getDevIO()->write(getComponent()->getName(),time);
    }
    catch (ACSErr::ACSbaseExImpl& ex) {
        _ADD_BACKTRACE(ComponentErrors::InitializationProblemExImpl,impl,ex,"SkarabImpl::execute()");
        throw impl;
    }
    try {
        CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
        ACS_LOG(LM_FULL_INFO,"SkarabImpl::execute()",(LM_INFO,"SOCKET_CONNECTING"));
        line->Init(&m_configuration);
    }
    catch (ACSErr::ACSbaseExImpl&) {
        // Release the command lock before destroying its secure area.
        deleteAll();
        throw;
    }
    try {
        m_controlThread->resume();
        startPropertiesMonitoring();
    }
    catch (acsthreadErrType::CanNotStartThreadExImpl& E) {
        _ADD_BACKTRACE(ComponentErrors::ThreadErrorExImpl,__dummy,E,"SkarabImpl::execute");
        deleteAll();
        throw __dummy;
    }
    catch (ACSErrTypeCommon::NullPointerExImpl& E) {
        _ADD_BACKTRACE(ComponentErrors::ThreadErrorExImpl,__dummy,E,"SkarabImpl::execute");
        deleteAll();
        throw __dummy;
    }
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::execute()",(LM_INFO,"COMPSTATE_OPERATIONAL"));
}

void SkarabImpl::deleteAll()
{
    if (m_initialized) {
        if (m_senderThread!=NULL) {
            if (m_pointingRecorder) {
                m_senderThread->stopPointing();
            }
            m_senderThread->suspend();
        }
        if (m_controlThread!=NULL) {
            m_controlThread->suspend();
        }
        if (m_senderThread!=NULL) {
            getContainerServices()->getThreadManager()->destroy(m_senderThread);
            m_senderThread=NULL;
            ACS_LOG(LM_FULL_INFO,"SkarabImpl::deleteAll()",(LM_NOTICE,"SKARAB_SENDER_DESTROYED"));
        }
        if (m_controlThread!=NULL) {
            getContainerServices()->getThreadManager()->destroy(m_controlThread);
            m_controlThread=NULL;
            ACS_LOG(LM_FULL_INFO,"SkarabImpl::deleteAll()",(LM_NOTICE,"SKARAB_SUPERVISOR_DESTROYED"));
        }
        if (m_parser) {
            delete m_parser;
            m_parser=NULL;
        }
        if (m_commandLine) {
            delete m_commandLine;
            m_commandLine=NULL;
        }
        _IRA_LOGFILTER_FLUSH;
        _IRA_LOGFILTER_DESTROY;
        ACS_LOG(LM_FULL_INFO,"SkarabImpl::deleteAll()",(LM_INFO,"LOGS_FLUSHED"));
        m_initialized=false;
    }
}

void SkarabImpl::cleanUp()
{
    AUTO_TRACE("SkarabImpl::cleanUp()");
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::cleanUp()",(LM_NOTICE,"SKARAB_CLEANUP_BEGIN"));
    stopPropertiesMonitoring();
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::cleanUp()",(LM_NOTICE,"SKARAB_MONITORING_STOPPED"));
    deleteAll();
    CharacteristicComponentImpl::cleanUp();
}

void SkarabImpl::aboutToAbort()
{
    AUTO_TRACE("SkarabImpl::aboutToAbort()");
    deleteAll();
}

void SkarabImpl::connect(bulkdata::BulkDataReceiver_ptr receiver)
{
    const bool pointing = !CORBA::is_nil(receiver) && receiver->_is_a("IDL:alma/Management/CalibrationTool:1.0");
    BulkDataSenderDefaultImpl::connect(receiver);
    m_pointingRecorder = pointing;
}

void SkarabImpl::disconnect()
{
    if (m_pointingRecorder) {
        m_senderThread->stopPointing();
        m_senderThread->suspend();
        // An aborted scan may disconnect without calling terminate().
        CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
        line->finishPointing();
    }
    BulkDataSenderDefaultImpl::disconnect();
    m_pointingRecorder = false;
}

void SkarabImpl::sendHeader() throw (CORBA::SystemException, BackendsErrors::BackendsErrorsEx,
        ComponentErrors::ComponentErrorsEx)
{
    AUTO_TRACE("SkarabImpl::sendHeader()");
    Backends::TMainHeader header = {};
    Backends::TSectionHeader chHeader[MAX_SECTION_NUMBER] = {};
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->verifyHeader();
    } catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    } catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    line->fillMainHeader(header);
    if (header.sections <= 0 || header.sections > MAX_SECTION_NUMBER) {
        _EXCPT(BackendsErrors::TXErrorExImpl, impl, "SkarabImpl::sendHeader()");
        impl.setDetails("Configure at least one valid SKARAB section before sending headers");
        throw impl.getBackendsErrorsEx();
    }
    line->fillChannelHeader(chHeader,MAX_SECTION_NUMBER);
    if (m_pointingRecorder) {
        // Keep noData for the external backend. The dump carries only auxiliary powers.
        header.integration = 0;
        header.sampleSize = sizeof(double);
        for (long section = 0; section < header.sections; ++section) {
            chHeader[section].bins = 0;
            // The Scheduler selects a section and uses its first input for the beam model.
            chHeader[section].inputs = 1;
        }
        try {
            m_senderThread->preparePointing(header, chHeader, line->prepareScale());
            line->startDataAcquisition();
        }
        catch (ACSErr::ACSbaseExImpl& ex) {
            m_senderThread->stopPointing();
            _ADD_BACKTRACE(BackendsErrors::TXErrorExImpl, impl, ex, "SkarabImpl::sendHeader()");
            impl.setDetails("Cannot prepare the SKARAB pointing transfer");
            throw impl.getBackendsErrorsEx();
        }
        catch (const std::exception& ex) {
            m_senderThread->stopPointing();
            _EXCPT(BackendsErrors::TXErrorExImpl, impl, "SkarabImpl::sendHeader()");
            impl.setDetails(ex.what());
            throw impl.getBackendsErrorsEx();
        }
        return;
    }
    char buffer[sizeof(Backends::TMainHeader)+header.sections*sizeof(Backends::TSectionHeader)];

    memcpy(buffer,(void *)&header,sizeof(Backends::TMainHeader));
    memcpy(buffer+sizeof(Backends::TMainHeader),(void *)chHeader,header.sections*sizeof(Backends::TSectionHeader));

    #ifndef BKD_DEBUG
    try {
        getSender()->startSend(FLOW_NUMBER,(const char*)buffer,
                sizeof(Backends::TMainHeader)+header.sections*sizeof(Backends::TSectionHeader));
    }
    catch (AVStartSendErrorExImpl& ex) {
        _ADD_BACKTRACE(BackendsErrors::TXErrorExImpl,impl,ex,"SkarabImpl::sendHeader()");
        impl.setDetails("main header could not be sent");
        impl.log(LM_DEBUG);
        throw impl.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,impl,"SkarabImpl::sendHeader()");
        impl.log(LM_DEBUG);
        throw impl.getComponentErrorsEx();
    }
    ACS_LOG(LM_FULL_INFO,"SkarabImpl::sendHeader()",(LM_INFO,"HEADERS_SENT"));
    #endif
    try {
        line->startDataAcquisition();
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::sendHeader()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

// Command failures are logged in CCommandLine. Propagate their ACS traces
// without logging them again at DEBUG on a reusable ORB thread.
void SkarabImpl::terminate() throw (CORBA::SystemException, BackendsErrors::BackendsErrorsEx,
        ComponentErrors::ComponentErrorsEx)
{
    AUTO_TRACE("SkarabImpl::terminate()");
    if (m_pointingRecorder) {
        m_senderThread->stopPointing();
        m_senderThread->suspend();
        CSecAreaResourceWrapper<CCommandLine> pointingLine=m_commandLine->Get();
        pointingLine->finishPointing();
        return;
    }
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->stopDataAcquisition();
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::terminate()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::endSchedule() throw (CORBA::SystemException, BackendsErrors::BackendsErrorsEx,
        ComponentErrors::ComponentErrorsEx)
{
    AUTO_TRACE("SkarabImpl::endSchedule()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->endSchedule();
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::endSchedule()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::sendData(ACS::Time startTime) throw (CORBA::SystemException, BackendsErrors::BackendsErrorsEx,
        ComponentErrors::ComponentErrorsEx)
{

    AUTO_TRACE("SkarabImpl::sendData()");

    if (m_pointingRecorder) {
        bool started = false;
        try {
            CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
            line->verifyPointing();
            m_senderThread->setSleepTime(1000000); // 100 ms in ACS ticks
            m_senderThread->startPointing(startTime);
            started = true;
            m_senderThread->resume();
            line->setPointingSampling(true);
        }
        catch (ACSErr::ACSbaseExImpl& ex) {
            if (started) m_senderThread->stopPointing();
            _ADD_BACKTRACE(BackendsErrors::TXErrorExImpl, impl, ex, "SkarabImpl::sendData()");
            impl.setDetails("Cannot start polling SKARAB pointing samples");
            throw impl.getBackendsErrorsEx();
        }
        catch (const std::exception& ex) {
            if (started) m_senderThread->stopPointing();
            _EXCPT(BackendsErrors::TXErrorExImpl, impl, "SkarabImpl::sendData()");
            impl.setDetails(ex.what());
            throw impl.getBackendsErrorsEx();
        }
        return;
    }

    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->resumeDataAcquisition();
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::sendData()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::sendStop() throw (CORBA::SystemException, BackendsErrors::BackendsErrorsEx,
        ComponentErrors::ComponentErrorsEx)
{

    AUTO_TRACE("SkarabImpl::sendStop()");

    if (m_pointingRecorder) {
        m_senderThread->stopPointing();
        m_senderThread->suspend();
    }

    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        if (m_pointingRecorder) {
            line->setPointingSampling(false);
        }
        else {
            line->suspendDataAcquisition();
        }
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::sendStop()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }

    try {
        getSender()->stopSend(FLOW_NUMBER);
    }
    catch (AVStopSendErrorExImpl& ex) {
        _ADD_BACKTRACE(BackendsErrors::TXErrorExImpl,impl,ex,"SkarabImpl::sendStop()");
        impl.setDetails("stop message could not be sent");
        throw impl.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,impl,"SkarabImpl::sendStop()");
        throw impl.getComponentErrorsEx();
    }

    if (m_pointingRecorder) {
        return;
    }
    try {
        line->sendTargetFileName();
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::sendStop()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::setSection(CORBA::Long input,CORBA::Double freq,CORBA::Double bw,CORBA::Long feed,CORBA::Long pol,CORBA::Double sr,CORBA::Long bins) throw (
                CORBA::SystemException,ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::setSection()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->setConfiguration(input,freq,bw,feed,pol,sr,bins);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::setSection()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::setTargetFileName (const char * fileName) throw (CORBA::SystemException,ComponentErrors::ComponentErrorsEx,
        BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::setTargetFileName()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();

    line->setTargetFileName(fileName);
}

ACS::doubleSeq *SkarabImpl::getRms() throw (CORBA::SystemException,
        ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::getRms()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    ACS::doubleSeq_var rms=new ACS::doubleSeq;
    try {
        line->getRms(rms);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::getRms()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
    return rms._retn();
}

ACS::doubleSeq *SkarabImpl::getTpi() throw (CORBA::SystemException,
        ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::getTpi()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    ACS::doubleSeq_var tpi=new ACS::doubleSeq;
    try {
        line->getTpi(tpi);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::getTpi()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
    return tpi._retn();
}

ACS::doubleSeq * SkarabImpl::getZero () throw (CORBA::SystemException,
        ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::getZero()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    ACS::doubleSeq_var tpi=new ACS::doubleSeq;
    try {
        line->getZero(tpi);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::getZero()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
    return tpi._retn();
}

void SkarabImpl::setKelvinCountsRatio(const ACS::doubleSeq& ratio, const ACS::doubleSeq& tsys) throw (CORBA::SystemException)
{
    AUTO_TRACE("SkarabImpl::setKelvinCountsRatio()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    line->saveTsys(tsys,ratio);
}

void SkarabImpl::enableChannels(const ACS::longSeq& enable) throw (CORBA::SystemException,ComponentErrors::ComponentErrorsEx,
        BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::enableChannels()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->setEnabled(enable);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::enableChannels()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::setTime() throw (CORBA::SystemException,ComponentErrors::ComponentErrorsEx,
        BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::setTime()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->setTime();
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::setTime()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::setAttenuation(CORBA::Long input,CORBA::Double att) throw (CORBA::SystemException,ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::setAttenutation()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->setAttenuation(input,att);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::setAttenutation()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::setTsysRange(CORBA::Double freq,CORBA::Double bw) throw (CORBA::SystemException,ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::setTsysRange()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->setTsysRange(freq,bw);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        ex.log(LM_DEBUG);
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::setTsysRange()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

CORBA::Long SkarabImpl::getInputs(ACS::doubleSeq_out freq,ACS::doubleSeq_out bandWidth,ACS::longSeq_out feed,ACS::longSeq_out ifNumber) throw (CORBA::SystemException,
        ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    long inputs;
    ACS::longSeq pol;
    AUTO_TRACE("SkarabImpl::getInputs()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->requireInitialized();
    } catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    } catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    freq=new ACS::doubleSeq;
    bandWidth=new ACS::doubleSeq;
    feed=new ACS::longSeq;
    ifNumber=new ACS::longSeq;
    line->getFeed(*feed);
    line->getFrequency(*freq);
    line->getInputsNumber(inputs);
    line->getBandWidth(*bandWidth);
    line->getIFs(*ifNumber);
    return inputs;
}


void SkarabImpl::activateNoiseCalibrationSwitching(CORBA::Long interleave) throw (CORBA::SystemException,
        ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::activateNoiseCalibrationSwitching()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->activateCalSwitching(interleave);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::activateNoiseCalibrationSwitching()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::initialize(const char * configuration) throw (CORBA::SystemException,
        ComponentErrors::ComponentErrorsEx,BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::initialize()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->setup(configuration);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::initialize()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

void SkarabImpl::setIntegration(CORBA::Long Integration) throw (CORBA::SystemException,ComponentErrors::ComponentErrorsEx,
        BackendsErrors::BackendsErrorsEx)
{
    AUTO_TRACE("SkarabImpl::setIntegration()");
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        line->setIntegration(Integration);
    }
    catch (ComponentErrors::ComponentErrorsExImpl& ex) {
        throw ex.getComponentErrorsEx();
    }
    catch (BackendsErrors::BackendsErrorsExImpl& ex) {
        throw ex.getBackendsErrorsEx();
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl,dummy,"SkarabImpl::setIntegration()");
        dummy.log(LM_DEBUG);
        throw dummy.getComponentErrorsEx();
    }
}

char* SkarabImpl::getConfiguration() throw (CORBA::SystemException)
{
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        return line->getConfiguration();
    } catch (ACSErr::ACSbaseExImpl& ex) {
        // The IDL of this getter does not declare user exceptions.
        ex.log(LM_ERROR);
        throw CORBA::TRANSIENT();
    } catch (...) {
        throw CORBA::UNKNOWN();
    }
}

char* SkarabImpl::getCommProtVersion() throw (CORBA::SystemException)
{
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        return line->getCommProtVersion();
    } catch (ACSErr::ACSbaseExImpl& ex) {
        // The IDL of this getter does not declare user exceptions.
        ex.log(LM_ERROR);
        throw CORBA::TRANSIENT();
    } catch (...) {
        throw CORBA::UNKNOWN();
    }
}

CORBA::Boolean SkarabImpl::command(const char *cmd,CORBA::String_out answer) throw (CORBA::SystemException)
{
    AUTO_TRACE("SkarabImpl::command()");
    IRA::CString out;
    bool res;
    bool dmedCommand = false;
    // Serialize the synchronous parser and both DIMED interfaces on the same lock.
    CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
    try {
        // SimpleParser binds a command name to one arity. Keep the existing
        // two-argument SRT parser, including its legacy wildcard semantics.
        const std::string command(cmd ? cmd : "");
        const std::string prefix = "setAttenuation=";
        dmedCommand = line->usesDMed() && command.compare(0, prefix.size(), prefix) == 0;
        if (dmedCommand) {
            line->setDMedAttenuation(command.substr(prefix.size()));
            out = "setAttenuation\\";
        } else {
            m_parser->run(cmd,out);
        }
        res=true;
    }
    catch (ParserErrors::ParserErrorsExImpl &ex) {
        res=false;
    }
    catch (ACSErr::ACSbaseExImpl& ex) {
        if (dmedCommand) {
            IRA::CString detail;
            SimpleParser::CFormatter<ACSErr::ACSbaseExImpl>::exceptionToUser(ex, detail);
            out = IRA::CString("setAttenuation?") + detail;
        }
        ex.log(LM_ERROR); // the errors resulting from the execution are logged here as stated in the documentation of CommandInterpreter interface, while the parser errors are never logged.
        res=false;
    }
    catch (...) {
        _EXCPT(ComponentErrors::UnexpectedExImpl, impl, "SkarabImpl::command()");
        impl.log(LM_ERROR);
        out = "Unexpected SKARAB command error";
        res = false;
    }
    answer=CORBA::string_dup((const char *)out);
    return res;
}

_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROuLongLong,m_ptime,time);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROstring,m_pbackendName,backendName);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROdoubleSeq,m_pbandWidth,bandWidth);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROdoubleSeq,m_pfrequency,frequency);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROdoubleSeq,m_psampleRate,sampleRate);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROdoubleSeq,m_pattenuation,attenuation);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROlongSeq,m_ppolarization,polarization);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROlongSeq,m_pbins,bins);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROlong,m_pinputsNumber,inputsNumber);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROlong,m_pintegration,integration);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROpattern,m_pstatus,status);
_PROPERTY_REFERENCE_CPP(SkarabImpl,Management::ROTBoolean,m_pbusy,busy);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROlongSeq,m_pfeed,feed);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROdoubleSeq,m_ptsys,systemTemperature);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROlong,m_psectionsNumber,sectionsNumber);
_PROPERTY_REFERENCE_CPP(SkarabImpl,ACS::ROlongSeq,m_pinputSection,inputSection);

/* --------------- [ MACI DLL support functions ] -----------------*/
#include <maciACSComponentDefines.h>
MACI_DLL_SUPPORT_FUNCTIONS(SkarabImpl)
