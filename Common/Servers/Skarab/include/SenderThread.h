#ifndef _SENDERTHREAD_H_
#define _SENDERTHREAD_H_
/* ************************************************************************************************************ */
/* OAC Osservatorio Astronomico di Cagliari                                                                     */
/* $Id: SRTMistralImpl.h,v 1.1 2023-01-09 14:15:07 c.migoni Exp $						                        */
/*                                                                                                              */
/* This code is under GNU General Public Licence (GPL).                                                         */
/*                                                                                                              */
/* Who                                when            What                                                      */
/* Carlo Migoni(carlo.migoni@inaf.it) 16/03/2023      Creation                                                  */
/* Carlo Migoni(carlo.migoni@inaf.it)                                                                           */


#include <acsThread.h>
#include <BackendsDefinitionsC.h>
#include <IRA>
#include "CommandChannel.h"
#include "Calibration.h"
#include <atomic>
#include <mutex>
#include <vector>

class SkarabImpl;
class CConfiguration;

/** Poll one feed for the Calibration Tool. FITS spectra are recorded externally. */
class CSenderThread : public ACS::Thread
{
public:
    struct TSenderParameter {
        SkarabImpl *sender;
        CConfiguration *configuration;
    };

    CSenderThread(const ACE_CString& name, TSenderParameter *par,
                  const ACS::TimeInterval& responseTime = ThreadBase::defaultResponseTime,
                  const ACS::TimeInterval& sleepTime = ThreadBase::defaultSleepTime);
    ~CSenderThread();

    virtual void onStart();
    virtual void onStop();
    virtual void runLoop();

    /** Publish the selected feed header and remember its IF order. */
    void preparePointing(const Backends::TMainHeader& header, const Backends::TSectionHeader* sections,
                         const SkarabControl::PointingScale& scale);
    void startPointing(ACS::Time startTime);
    void stopPointing();

private:
    SkarabImpl *m_sender;
    CConfiguration *m_configuration;
    std::mutex m_pointingMutex;
    SkarabControl::Channel m_pointingSocket;
    SkarabControl::PointingScale m_scale;
    std::vector<long> m_pointingIFs;
    std::atomic<bool> m_pointingActive;
    ACS::Time m_pointingStartTime;
    ACS::Time m_lastPointingTime;
    void pollPointing();
    ACS::Time readPointingSample(double (&power)[2]);
};

#endif /*_SENDERTHREAD_H_*/
