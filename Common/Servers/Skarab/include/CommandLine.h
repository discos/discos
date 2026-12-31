#ifndef _COMMANDLINE_H_
#define _COMMANDLINE_H_

/* ************************************************************************************************************ */
/* OAC Osservatorio Astronomico di Cagliari                                                                     */
/* $Id: SRTMistralImpl.h,v 1.1 2023-01-09 14:15:07 c.migoni Exp $						                        */
/*                                                                                                              */
/* This code is under GNU General Public Licence (GPL).                                                         */
/*                                                                                                              */
/* Who                                when            What                                                      */
/* Carlo Migoni(carlo.migoni@inaf.it) 16/03/2023      Creation                                                  */
/* Carlo Migoni(carlo.migoni@inaf.it)                                                                           */

#include <IRA>
#include <ComponentErrors.h>
#include <BackendsErrors.h>
#include <SkarabS.h>
#include <TotalPowerS.h>
#include <ReceiversBossC.h>
#include <SchedulerC.h>
#include <string>
#include <sstream>
#include <DiscosBackendProtocol>
#include "Common.h"
#include "CommandChannel.h"
#include "DMedClient.h"
#include "BackendState.h"
#include "ReceiverWindow.h"
#include "Calibration.h"
#include "Configuration.h"

#define GAVINO "MANAGEMENT/Gavino"
#define PALMIRO "MANAGEMENT/Palmiro"

using namespace maci;
using namespace DiscosBackend;
using namespace std;

/**
 * Controls the SKARAB backend using one serialized command channel.
 * @author <a href=mailto:carlo.migoni@inaf.it>Carlo Migoni</a>,
 * Osservatorio Astronomico di Cagliari, Italia
 * <br> 
*/
class CCommandLine
{
public:
    explicit CCommandLine(ContainerServices *service);
    virtual ~CCommandLine();

    /** Verify the frontend greeting and acquire the station services. */
    void Init(CConfiguration *config);
    /** Load a named profile for the current receiver and verify the applied settings. */
    void setup(const char *conf);
    char* getConfiguration();
    char* getCommProtVersion();
    void requireInitialized(bool allowReselection = false);
    void backendPark();
    void freezeCalibration();

    /** Retune the IF on all FPGAs. The section must exist and nonnegative
     *  layout parameters must match its current profile and feed selection. */
    void setConfiguration(const long& inputId, const double& freq, const double& bw,
                          const long& feed, const long& pol, const double& sr, const long& bins);
    /** Select a pair of feeds in order. Repeat an ID for one feed, or use 7,7 for all KKG feeds. */
    void setEnabled(const ACS::longSeq& en);
    /** Request 5..1000 ms. The property reports effective integer milliseconds. */
    void setIntegration(const long& integration);
    void getIntegration(long& milliseconds) const { milliseconds = m_integration; }
    void activateCalSwitching(const long& interleave);

    // Input vectors contain IF0 then IF1 for each selected feed.
    void getInputsNumber(long& inputs) const { inputs = m_inputsNumber; }
    void getFrequency(ACS::doubleSeq& freq) const;
    void getBandWidth(ACS::doubleSeq& bw);
    void getFeed(ACS::longSeq& feed) const;
    void getIFs(ACS::longSeq& ifs) const;
    void getInputSection(ACS::longSeq& inpSection) const;

    // Full Stokes combines each pair of inputs into one spectral section.
    long sectionNumber() const { return m_sectionsNumber; }
    void getFrequencyAttr(ACS::doubleSeq& freq) const;
    void getBandWidthAttr(ACS::doubleSeq& bw) const;
    void getFeedAttr(ACS::longSeq& feed) const;
    void getSampleRate(ACS::doubleSeq& sr) const;
    void getBins(ACS::longSeq& bins) const;
    void getPolarization(ACS::longSeq& pol) const;

    /** Set one logical input via TotalPower at SRT or DIMED board 8 at Medicina. */
    void setAttenuation(const long& inputId, const double& attenuation);
    bool usesDMed() const { return m_med; }
    /** Parse the Medicina command forms for one or both IFs of feed 0. */
    void setDMedAttenuation(const std::string& args);
    /** Return cached input levels in selection order. Unknown DIMED levels raise an error. */
    void getAttenuation(ACS::doubleSeq& att);

    void getTpi(ACS::doubleSeq& tpi);
    void getRms(ACS::doubleSeq& rms);
    /** Return a zero reference for each input after validating a complete TPI reply. */
    void getZero(ACS::doubleSeq& tpi);
    void setTsysRange(const double& freq, const double& bw);
    void saveTsys(const ACS::doubleSeq& tsys, const ACS::doubleSeq& ratio);
    void getTsys(ACS::doubleSeq& tsys);
    SkarabControl::PointingScale prepareScale();
    void verifyPointing();

    void getBackendStatus(DWORD& status);
    bool getIsBusy() const { return m_state.busy(); }
    /** Report frontend time in ACS ticks since 1582-10-15. */
    void getTime(ACS::Time& tt);
    /** Check the externally disciplined clock and report out-of-tolerance time. */
    void setTime();
    /** Periodic status, clock and configuration check. */
    void checkTime();

    /** Revalidate the receiver, profile and readbacks before building a header. */
    void verifyHeader();
    void fillMainHeader(Backends::TMainHeader& bkd);
    void fillChannelHeader(Backends::TSectionHeader *chHr, const long& size);
    void requireIdleTransfer() const;
    void requireSuspended() const;
    /** Prepare a suspended transfer for the current recorder. */
    void startDataAcquisition();
    void resumeDataAcquisition();
    void suspendDataAcquisition();
    void stopDataAcquisition();
    void setPointingSampling(bool sampling);
    void finishPointing();
    void setTargetFileName(const char *fileName);
    void sendTargetFileName();
    void endSchedule();

private:

    ContainerServices* m_services;
    Backends::TotalPower_var m_totalPower;
    /** This is the reference to the receiver boss component */
    Receivers::ReceiversBoss_var m_receiversBoss;
    Management::Scheduler_var m_Scheduler;


    using Transfer = SkarabControl::BackendState::Transfer;
    SkarabControl::BackendState m_state;
    SkarabControl::Channel m_channel;
    bool m_med = false;
    bool m_levelsValid = false;
    void updateDMed(const SkarabControl::DMedChange* change = nullptr);
    std::string receiverCode();
    void verifyReceiver();
    SkarabControl::FrontendContext frontendContext() const;
    void verifyFrontend(unsigned long limitUs = 0);
    void checkInitialized(bool allowReselection) const;
    void logWindow(const SkarabControl::ReceiverBand& band, double first, double width, bool manual);
    void checkReceiverBands(const SkarabControl::ReceiverBand& band, bool initializing);
    double m_receiverLO[MAX_SECTION_NUMBER] = {};
    bool m_confirmed[MAX_SECTION_NUMBER] = {};
    void observeLevel(long physical, double level, bool confirmed);
    void refreshIntegration(long requested, unsigned long limitUs = 0);
    void logDdcOffset();
    bool m_customFrequency = false;
    double m_effectiveSeconds = 0;
    long m_requestedMs = 0;
    std::string m_activeSetup;
    std::string m_frontendState;
    bool m_stopConfirmed = false;
    bool m_verifySetup = false;
    CConfiguration *m_configuration;
    IRA::CString m_targetFileName;

    // Attenuations are indexed by physical feed/IF. Spectral settings are
    // common to all boards. Calibration follows the same physical mapping.
    double m_attenuation[MAX_SECTION_NUMBER];
    double m_bandWidth[MAX_SECTION_NUMBER];
    double m_frequency[MAX_SECTION_NUMBER];
    double m_sampleRate[MAX_SECTION_NUMBER];
    Backends::TPolarization m_polarization[MAX_SECTION_NUMBER];
    long m_bins[MAX_SECTION_NUMBER];
    SkarabControl::FeedSelection m_selection{7, 7};
    long m_integration = 0;
    long m_sectionsNumber;
    long m_inputsNumber;
    bool m_calSwitchingEnabled;
    SkarabControl::Calibration m_calibration;

    void getSample(ACS::doubleSeq& tpi, bool zero);
    void initializeConfiguration(const CConfiguration::TBackendSetup& setup,
                                 double start, double sampleRate);

    void openChannel(unsigned long limitUs = 0);
    void refreshStatus(bool verify, unsigned long limitUs = 0);
    ACS::Time toAcsTime(const SkarabControl::Reply& reply) const;
    void selectInputs(SkarabControl::FeedSelection selection);
    void loadAttenuations();
    long firstInput(long section) const { return m_stokes ? 2 * section : section; }
    void stopSubscan();
    void invalidateConfiguration();
    void checkIdle();
    [[noreturn]] void reportCommandError(const char* routine, const std::string& command, const SkarabControl::Error& error);
    SkarabControl::Reply sendBackendCommand(Message request, unsigned long limitUs = 0);

    bool m_SkarabInitialized;
    bool m_stokes;
    long m_configuredInputs = 0;
    IRA::CString m_recstr;
};

#endif /*_COMMANDLINE_H_*/
