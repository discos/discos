// $Id: ControlThread.cpp,v 1.1 2011-03-14 14:15:07 c.migoni Exp $

#include "ControlThread.h"
#include <LogFilter.h>

_IRA_LOGFILTER_IMPORT;

namespace {
// Bound the sleep between ACS lifecycle checks without polling the FPGA more often.
const ACS::TimeInterval maxSleep = 5000000; // 500 ms in 100 ns ticks
}

CControlThread::CControlThread(const ACE_CString& name,CSecureArea<CCommandLine> *parameter,const ACS::TimeInterval& responseTime,
		const ACS::TimeInterval& sleepTime) :
	ACS::Thread(name,responseTime,sleepTime > maxSleep ? maxSleep : sleepTime),
	m_pData(parameter),
	m_checkPeriod(sleepTime * 100LL),
	m_nextCheck(std::chrono::steady_clock::now())
{
	AUTO_TRACE("CControlThread::CControlThread()");
}
 
 CControlThread::~CControlThread()
 {
		AUTO_TRACE("CControlThread::~CControlThread()");
 }
 
 void CControlThread::onStart()
 {
 	AUTO_TRACE("CControlThread::onStart()");
 }

 void CControlThread::onStop()
 {
 	 AUTO_TRACE("CControlThread::onStop()");
 }
 
void CControlThread::runLoop()
{
	const auto now = std::chrono::steady_clock::now();
	if (now < m_nextCheck) return;
	// Schedule before the call so a failed poll also respects ControlSleepTime.
	m_nextCheck = now + m_checkPeriod;
	try {
		IRA::CSecAreaResourceWrapper<CCommandLine> line=m_pData->Get();
		line->checkTime();
	}
	catch (ACSErr::ACSbaseExImpl& E) {
		_ADD_BACKTRACE(ComponentErrors::WatchDogErrorExImpl,_dummy,E,"CControlThread::runLoop()");
		_dummy.setReason("SKARAB status, clock or configuration check failed");
		_IRA_LOGFILTER_LOG_EXCEPTION(_dummy,LM_ERROR);
	 }
}
 
