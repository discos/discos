// $Id: CommandLine.cpp,v 1.3 2011-05-12 14:14:31 c.migoni Exp $

#include <LogFilter.h>
#include "CommandLine.h"
#include <Definitions.h>
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cctype>
#include <iomanip>
#include <locale>

_IRA_LOGFILTER_IMPORT;

CCommandLine::CCommandLine(ContainerServices *service) : m_services(service)
{
    m_configuration = NULL;
    m_sectionsNumber = m_inputsNumber = 0;
    m_stokes = m_SkarabInitialized = m_calSwitchingEnabled = false;
}


CCommandLine::~CCommandLine() = default;

void CCommandLine::Init(CConfiguration *config)
{
    AUTO_TRACE("CCommandLine::Init()");
    m_configuration = config;
    const char* station = std::getenv("STATION");
    const char* superVisorName;
    if (station && std::string(station) == "SRT") superVisorName = GAVINO;
    else if (station && std::string(station) == "Medicina") superVisorName = PALMIRO;
    else {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::Init()");
        impl.setReason("Missing or unsupported STATION for SKARAB");
        throw impl;
    }
    m_med = std::string(station) == "Medicina";
    openChannel();

    m_totalPower = Backends::TotalPower::_nil();
    if (m_med) {
        ACS_LOG(LM_FULL_INFO, "CCommandLine::Init()",
                (LM_NOTICE, "SKARAB_DMED board=8 host=%s port=%d writable=%d",
                 (const char*)config->dmedAddress(), int(config->dmedPort()), int(config->dmedWritable())));
    } else {
        try {
            m_totalPower = m_services->getComponent<Backends::TotalPower>("BACKENDS/TotalPower");
        }
        catch (maciErrType::CannotGetComponentExImpl& ex) {
            _ADD_BACKTRACE(ComponentErrors::CouldntGetComponentExImpl,Impl,ex,"CCommandLine::Init()");
            Impl.setComponentName("BACKENDS/TotalPower");
            throw Impl;
        }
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
        m_calibration.reset();
        if (m_state.enabledSession) m_state.selectionUnknown = true;
        throw;
    }
    m_state.ended();
    m_stopConfirmed = true;
    if (m_SkarabInitialized) {
        selectInputs({7, 7});
        verifyFrontend();
    }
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
    verifyReceiver();
    sendBackendCommand(Command::freezeCalibration());
    ACS_LOG(LM_FULL_INFO,"CCommandLine::freezeCalibration()",(LM_NOTICE,"SKARAB_CALIBRATION_FROZEN"));
}

void CCommandLine::startDataAcquisition()
{
    requireIdleTransfer();
    // A prepared header alone does not require a remote stop.
    m_stopConfirmed = true;
    m_state.transfer = Transfer::Suspended;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::startDataAcquisition()",(LM_NOTICE,"SKARAB_TRANSFER_PREPARED"));
}

void CCommandLine::resumeDataAcquisition()
{
    requireSuspended();
    requireInitialized();
    verifyReceiver();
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
}

void CCommandLine::suspendDataAcquisition()
{
    AUTO_TRACE("CCommandLine::suspendDataAcquisition()");
    stopSubscan();
    if (m_state.transferring()) m_state.transfer = Transfer::Suspended;
    ACS_LOG(LM_FULL_INFO,"CCommandLine::suspendDataAcquisition()",(LM_NOTICE,"TRANSFER_JOB_SUSPENDED"));
}

void CCommandLine::setDMedAttenuation(const std::string& args)
{
    SkarabControl::DMedChange change{};
    try {
        change = SkarabControl::DMedChange::parse(args);
    } catch (const std::invalid_argument& ex) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setDMedAttenuation()");
        impl.setReason(ex.what());
        throw impl;
    }
    requireInitialized();
    requireIdleTransfer();
    updateDMed(&change);
}

void CCommandLine::updateDMed(const SkarabControl::DMedChange* change)
{
    if (!m_med || m_configuredInputs != 2) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::updateDMed()");
    }
    if (change) {
        if (!m_configuration->dmedWritable()) {
            _EXCPT(ComponentErrors::NotAllowedExImpl, impl, "CCommandLine::updateDMed()");
            impl.setReason("DIMED writes disabled in SKARAB CDB");
            throw impl;
        }
        verifyReceiver();
    }
    try {
        const SkarabControl::DMedClient client((const char*)m_configuration->dmedAddress(),
                                               m_configuration->dmedPort(), m_configuration->dmedWritable());
        const auto levels = change ? client.apply(*change) : client.read();
        for (int i = 0; i < 2; ++i) {
            const double level = levels[i ? SkarabControl::DMedClient::right : SkarabControl::DMedClient::left];
            observeLevel(i, level, true);
        }
        m_levelsValid = true;
        if (change) {
            ACS_LOG(LM_FULL_INFO, "CCommandLine::updateDMed()",
                    (LM_NOTICE, "SKARAB_DMED_VERIFIED board=8 feed=0 L=%.1f R=%.1f unit=dB",
                     m_attenuation[0], m_attenuation[1]));
        }
    } catch (const std::exception& ex) {
        m_calibration.reset();
        m_levelsValid = false;
        const std::string reason = std::string("SKARAB_DMED_ERROR board=8 operation=") +
                                   (change ? "write" : "read") + " reason=" + ex.what();
        _IRA_LOGFILTER_LOG(LM_ERROR, "CCommandLine::updateDMed()", reason.c_str());
        _EXCPT(ComponentErrors::OperationErrorExImpl, impl, "CCommandLine::updateDMed()");
        impl.setReason(reason.c_str());
        throw impl;
    }
}

void CCommandLine::observeLevel(long physical, double level, bool confirmed)
{
    if (!confirmed || m_attenuation[physical] != level)
        m_calibration.invalidate(physical);
    m_attenuation[physical] = level;
    m_confirmed[physical] = confirmed;
}

void CCommandLine::loadAttenuations()
{
    if (m_med) {
        updateDMed();
        return;
    }
    // A reduced selection must not overwrite the mapping of other boards.
    bool seen[MAX_SECTION_NUMBER] = {};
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
                    const long channel = SkarabControl::totalPowerInput(count, feeds.in(), ifs.in(), i / 2, i % 2);
                    if (channel >= 0 && levels[channel] >= MIN_ATTENUATION && levels[channel] <= MAX_ATTENUATION) {
                        seen[i] = true;
                        observeLevel(i, levels[channel], true);
                        ++matched;
                    }
                }
            }
        }
    } catch (CORBA::Exception& ex) {
        ACS_LOG(LM_FULL_INFO, "CCommandLine::loadAttenuations()",
                (LM_WARNING, "SKARAB_TP_READ_FAILED exception=%s", ex._name()));
    }
    for (long i = 0; i < m_configuredInputs; ++i)
        if (!seen[i]) observeLevel(i, m_attenuation[i], false);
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
    if (m_med) {
        const SkarabControl::DMedChange change{inputId == 0, inputId == 1, attenuation, attenuation};
        try {
            change.validate();
        } catch (const std::invalid_argument& ex) {
            _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setAttenuation()");
            impl.setReason(ex.what());
            throw impl;
        }
        requireIdleTransfer();
        updateDMed(&change);
        return;
    }
    if (attenuation < 0) return; // Keep the previous value.
    requireIdleTransfer();
    if (attenuation < MIN_ATTENUATION || attenuation > MAX_ATTENUATION) {
        _EXCPT(ComponentErrors::ValueOutofRangeExImpl, impl, "CCommandLine::setAttenuation()");
        impl.setValueName("attenuation");
        impl.setValueLimit(attenuation < MIN_ATTENUATION ? MIN_ATTENUATION : MAX_ATTENUATION);
        throw impl;
    }
    const long feed = m_selection.feed(inputId);
    const long ifNumber = m_selection.chain(inputId);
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
        // An exception after writing may leave the physical level unknown.
        const long physical = m_selection.physical(inputId);
        if (applied != m_attenuation[physical]) m_calibration.invalidate(physical);
        m_confirmed[physical] = false;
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
    m_attenuation[m_selection.physical(inputId)] = applied;
    ACS_LOG(LM_FULL_INFO, "CCommandLine::setAttenuation()",
            (LM_NOTICE, "TOTALPOWER_ATTENUATION input=%ld feed=%ld IF=%ld channel=%ld requested=%lf dB=%lf",
             inputId, feed, ifNumber, channel, attenuation, applied));
}

void CCommandLine::setTsysRange(const double& freq, const double& bw)
{
    AUTO_TRACE("CCommandLine::setTsysRange()");
    if (freq != 0 || bw != 0) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setTsysRange()");
        impl.setReason("SKARAB measures ADC power only. Use setTsysRange=0,0");
        throw impl;
    }
}

void CCommandLine::setConfiguration(const long& inputId,const double& freq,const double& bw,const long& feed,const long& pol, const double& sr,const long& bins)
{
    AUTO_TRACE("CCommandLine::setConfiguration()");
    checkIdle();
    requireInitialized();
    if (inputId < 0 || inputId >= m_sectionsNumber) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setConfiguration()");
        impl.setReason("SKARAB section out of range");
        throw impl;
    }
    const long first = firstInput(inputId);
    // set-section reprograms every FPGA. A different firmware, layout or
    // sampling rate must be selected by name to keep the catalog coherent.
    const long expectedPol = m_stokes ? 2 : static_cast<long>(m_polarization[inputId]);
    if (!std::isfinite(freq) || !std::isfinite(bw) || !std::isfinite(sr) ||
        (bw >= 0 && bw != m_bandWidth[first]) || (bins >= 0 && bins != m_bins[inputId]) ||
        (sr >= 0 && sr != m_sampleRate[inputId]) || (feed >= 0 && feed != m_selection.feed(first)) ||
        (pol >= 0 && pol != expectedPol)) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setConfiguration()");
        impl.setReason("Use initialize for SKARAB mode changes and enable for feed selection");
        throw impl;
    }
    verifyReceiver();
    if (freq < 0 || freq == m_frequency[first]) return;
    const auto band = SkarabControl::receiverBand(m_med, (const char*)m_recstr);
    if (!band || !band->usable(freq, m_bandWidth[first])) {
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setConfiguration()");
        impl.setReason("SKARAB window must fit in 0..1400 MHz and overlap the receiver IF");
        throw impl;
    }

    // The shared double serializer has a six significant digit default.
    std::ostringstream start;
    start.imbue(std::locale::classic());
    start << std::setprecision(17) << freq;
    auto args = Command::setSection(0, freq, m_bandWidth[first], 0, m_stokes ? 2 : 0,
                                    m_sampleRate[inputId], m_bins[inputId]).get_arguments();
    args[1] = start.str();
    try {
        sendBackendCommand(Message(REQUEST, "set-section", NOCODE, args));
        for (long i = 0; i < m_configuredInputs; ++i) {
            m_frequency[i] = freq;
        }
        m_calibration.reset();
        logWindow(*band, freq, m_bandWidth[first], true);
        m_customFrequency = true;
        verifyFrontend();
        refreshIntegration(0);
        logDdcOffset();
    } catch (...) {
        invalidateConfiguration();
        throw;
    }
    ACS_LOG(LM_FULL_INFO, "CCommandLine::setConfiguration()",
            (LM_NOTICE, "SKARAB_GLOBAL_IF section=%ld frequencyMHz=%.9f inputs=%ld calibration=required",
             inputId, freq, m_configuredInputs));
}

void CCommandLine::getTpi(ACS::doubleSeq& tpi)
{
    getSample(tpi,false);
}

void CCommandLine::getZero(ACS::doubleSeq& tpi)
{
    if (m_state.transfer == Transfer::Sampling) {
        _THROW_EXCPT(BackendsErrors::BackendBusyExImpl, "CCommandLine::getZero()");
    }
    getSample(tpi,true);
}

void CCommandLine::getSample(ACS::doubleSeq& tpi, bool zero)
{
    requireInitialized();
    SkarabControl::Reply reply;
    try {
        if (zero) {
            // The Scheduler reads OFF, zero, ON before publishing Tsys.
            m_calibration.reset();
            verifyReceiver();
            loadAttenuations();
        }
        reply = sendBackendCommand(Command::getTpi());
    } catch (...) {
        m_calibration.reset();
        throw;
    }
    // Publish only after validating the entire vector, including both polarizations.
    tpi.length(m_inputsNumber);
    for (long j = 0; j < m_inputsNumber; ++j) {
        tpi[j] = zero ? 0.0 : reply.samples[j];
    }
}

void CCommandLine::getRms(ACS::doubleSeq& rms)
{
    requireInitialized();
    const auto reply = sendBackendCommand(Command::getRms());
    rms.length(m_inputsNumber);
    for (long j = 0; j < m_inputsNumber; ++j) rms[j] = reply.samples[j];
}

void CCommandLine::setTargetFileName(const char *fileName)
{
    m_targetFileName = fileName;
}

void CCommandLine::sendTargetFileName()
{
    sendBackendCommand(Command::setFilename((const char*)m_targetFileName));
    ACS_LOG(LM_FULL_INFO,"CCommandLine::sendTargetFileName()",(LM_NOTICE,"SKARAB_FILENAME_ACCEPTED"));
}

std::string CCommandLine::receiverCode()
{
    auto read = [&](ACS::ROstring_ptr ref, const char* attribute) {
        if (CORBA::is_nil(ref)) {
            _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::receiverCode()");
        }
        ACSErr::Completion_var completion;
        CORBA::String_var value;
        value = ref->get_sync(completion.out());
        ACSErr::CompletionImpl result(completion.in());
        if (!result.isErrorFree()) {
            _ADD_BACKTRACE(ComponentErrors::CouldntGetAttributeExImpl, impl, result, "CCommandLine::receiverCode()");
            impl.setComponentName("RECEIVERS/Boss");
            impl.setAttributeName(attribute);
            throw impl;
        }
        std::string text(value.in() ? value.in() : "");
        for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return text;
    };
    try {
        ACS::ROstring_var ref = m_receiversBoss->actualSetup();
        std::string receiver = read(ref.in(), "actualSetup");
        if (m_med && (receiver == "CCC" || receiver == "CHC")) {
            ACS::ROstring_var mode = m_receiversBoss->mode();
            return SkarabControl::frontendCode(m_med, receiver, read(mode.in(), "mode"));
        }
        return receiver;
    } catch (CORBA::SystemException& ex) {
        _EXCPT(ComponentErrors::CORBAProblemExImpl, impl, "CCommandLine::receiverCode()");
        impl.setName(ex._name());
        impl.setMinor(ex.minor());
        throw impl;
    }
}

void CCommandLine::checkReceiverBands(const SkarabControl::ReceiverBand& band, bool initializing)
{
    // At SRT a single-feed receiver still has a catalog with fourteen ADC
    // inputs. Only ask the Boss for feed/IF pairs that physically exist.
    const std::string code(band.code);
    const unsigned count = code == "KKG" ? 14 : 2;
    ACS::longSeq feeds, chains;
    feeds.length(count);
    chains.length(count);
    for (unsigned i = 0; i < count; ++i) {
        feeds[i] = i / 2;
        chains[i] = i % 2;
    }
    ACS::doubleSeq_var freq, width, lo;
    ACS::longSeq_var pol;
    try {
        m_receiversBoss->getIFOutput(feeds, chains, freq.out(), width.out(), pol.out(), lo.out());
    } catch (CORBA::Exception& ex) {
        _EXCPT(ComponentErrors::OperationErrorExImpl, impl, "CCommandLine::checkReceiverBands()");
        impl.setReason(ex._name());
        throw impl;
    }
    if (freq->length() != count || width->length() != count ||
        pol->length() != count || lo->length() != count) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::checkReceiverBands()");
    }
    for (unsigned i = 0; i < count; ++i) {
        const bool right = (chains[i] == 1) != (code == "XXP");
        if (!band.matches(freq[i], width[i]) || !std::isfinite(lo[i]) ||
            pol[i] != (right ? Receivers::RCV_RCP : Receivers::RCV_LCP) ||
            (!initializing && std::abs(m_receiverLO[i] - lo[i]) > 1e-6)) {
            ACS_LOG(LM_FULL_INFO, "CCommandLine::checkReceiverBands()",
                    (LM_ERROR, "SKARAB_IF_MISMATCH receiver=%s input=%u start=%lf width=%lf LO=%lf pol=%ld expected_MHz=%lf..%lf",
                     band.code, i, freq[i], width[i], lo[i], static_cast<long>(pol[i]), band.lower(), band.upper()));
            _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::checkReceiverBands()");
        }
        if (initializing) m_receiverLO[i] = lo[i];
    }
}

void CCommandLine::verifyReceiver()
{
    try {
        const std::string receiver = receiverCode();
        const auto band = SkarabControl::receiverBand(m_med, receiver);
        if (!band || m_recstr.Compare(receiver.c_str()) != 0) {
            ACS_LOG(LM_FULL_INFO, "CCommandLine::verifyReceiver()",
                    (LM_ERROR, "SKARAB_RECEIVER_CHANGED expected=%s actual=%s", (const char*)m_recstr, receiver.c_str()));
            _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::verifyReceiver()");
        }
        checkReceiverBands(*band, false);
    } catch (...) {
        invalidateConfiguration();
        throw;
    }
}

void CCommandLine::logWindow(const SkarabControl::ReceiverBand& band, double first, double width, bool manual)
{
    const double useful = band.coverage(first, width);
    ACS_LOG(LM_FULL_INFO, "CCommandLine::logWindow()",
            (LM_NOTICE, "SKARAB_IF receiver=%s source=%s start_MHz=%.9f width_MHz=%.9f useful_MHz=%.9f",
             band.code, manual ? "manual" : "auto", first, width, useful));
    if (useful < width) {
        ACS_LOG(LM_FULL_INFO, "CCommandLine::logWindow()",
                (LM_WARNING, "SKARAB_PARTIAL_IF receiver=%s useful_MHz=%lf..%lf",
                 band.code, std::max(first, band.lower()), std::min(first + width, band.upper())));
    }
}

SkarabControl::FrontendContext CCommandLine::frontendContext() const
{
    // The catalog uses 3 for Full Stokes, set-section sends 2. XXP only
    // swaps the electrical polarizations, not the global firmware mode.
    return {
        {m_activeSetup, (const char*)m_recstr, m_frequency[0], m_bandWidth[0], m_sampleRate[0],
         m_bins[0], m_stokes ? (m_customFrequency ? 2 : 3) : 0, m_customFrequency},
        m_state.enabledSession, m_selection, m_inputsNumber, m_channel.legacySimulator()
    };
}

void CCommandLine::verifyFrontend(unsigned long limitUs)
{
    if (m_channel.legacySimulator()) return;
    const unsigned long timeout = m_configuration->getCommandLineTimeout();
    try {
        m_channel.verifyContext(frontendContext(), limitUs ? std::min(timeout, limitUs) : timeout);
        m_state.selectionUnknown = false;
    } catch (const SkarabControl::Error& ex) {
        // A transport failure revokes the scale in reportCommandError and
        // requires a full check on reconnect. A conflicting or unavailable
        // readback on a live connection requires a fresh initialize.
        if (m_channel.connected()) invalidateConfiguration();
        reportCommandError("CCommandLine::verifyFrontend()", "verify-context", ex);
    }
}

void CCommandLine::verifyHeader()
{
    requireIdleTransfer();
    refreshStatus(true);
    checkInitialized(false);
}

void CCommandLine::setup(const char *conf)
{
    checkIdle();
    CConfiguration::TBackendSetup setup;
    bool stokes = false;
    if (!conf || !SkarabControl::standardLayout(conf, stokes) ||
        !m_configuration->getSetupFromID(conf, setup) ||
        !SkarabControl::matchesMode(conf, setup.bandWidth, setup.bins) ||
        setup.sections != (m_med ? 2 : 14) || setup.beams != setup.sections / 2 ||
        setup.sections <= 0 || setup.sections > MAX_SECTION_NUMBER || setup.sections % 2) {
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
    }

    // A board always contributes a pair of ADC inputs, also in Full Stokes.
    // Reject incompatible metadata before the first hardware command.
    for (long i = 0; i < setup.sections; ++i) {
        const auto expected = stokes ? Backends::BKND_FULL_STOKES :
                              (i % 2 ? Backends::BKND_RCP : Backends::BKND_LCP);
        if (setup.section_boards[i] != i || setup.feed[i] != i / 2 || setup.ifs[i] != i % 2 ||
            setup.polarizations[i] != expected) {
            ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
                    (LM_ERROR,"SKARAB_INVALID_CDB_LAYOUT configuration=%s input=%ld",conf,i));
            _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
        }
    }

    const std::string receiver = receiverCode();
    const auto band = SkarabControl::receiverBand(m_med, receiver);
    if (!band) {
        invalidateConfiguration();
        ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
                (LM_ERROR,"SKARAB_UNKNOWN_IF configuration=%s receiver=%s",conf,receiver.c_str()));
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
    }
    const double start = band->start(setup.bandWidth);
    const double sampleRate = band->rate(setup.bandWidth);
    if (!band->usable(start, setup.bandWidth)) {
        if (m_recstr.Compare(receiver.c_str()) != 0) invalidateConfiguration();
        _EXCPT(ComponentErrors::ValidationErrorExImpl, impl, "CCommandLine::setup()");
        impl.setReason("SKARAB window incompatible with receiver IF. Select a narrower mode");
        throw impl;
    }
    invalidateConfiguration();
    try {
        checkReceiverBands(*band, true);
        logWindow(*band, start, setup.bandWidth, false);
        sendBackendCommand(Command::setReceiverName(receiver));
        sendBackendCommand(Command::setConfiguration(conf));
        const auto reported = sendBackendCommand(Command::getConfiguration());
        if (reported.fields[0] != conf) {
            ACS_LOG(LM_FULL_INFO, "CCommandLine::setup()",
                    (LM_ERROR, "SKARAB_MODE_MISMATCH requested=%s reported=%s",
                     conf, reported.fields[0].c_str()));
            _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::setup()");
        }
        m_recstr = receiver.c_str();
        m_stokes = stokes;
        initializeConfiguration(setup, start, sampleRate);
        m_configuredInputs = setup.sections;
        m_activeSetup = conf;
        selectInputs({7, 7});
        verifyFrontend();
        refreshIntegration(0);
        logDdcOffset();
        loadAttenuations();
    } catch (...) {
        invalidateConfiguration();
        ACS_LOG(LM_FULL_INFO,"CCommandLine::setup()",
                (LM_ERROR,"SKARAB_INITIALIZATION_FAILED configuration=%s receiver=%s",conf,receiver.c_str()));
        throw;
    }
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

void CCommandLine::setTime()
{
    // The FPGA clock is externally disciplined. Verify it rather than reporting
    // success on an empty operation.
    checkTime();
    if (m_state.clockError) {
        _EXCPT(ComponentErrors::OperationErrorExImpl, impl, "CCommandLine::setTime()");
        impl.setReason("SKARAB clock outside tolerance, check the external reference");
        throw impl;
    }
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
        if (interleave>0) {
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

    verifyReceiver();
    try {
        sendBackendCommand(Command::setEnable(en[0], en[1]));
    } catch (...) {
        // A failed receiver startup may have torn down the previous selection.
        // A subsequent successful enable or end-schedule establishes the mapping.
        m_calibration.reset();
        if (m_state.enabledSession || !m_channel.connected()) m_state.selectionUnknown = true;
        throw;
    }
    m_state.enabled();
    selectInputs(selection);
    verifyFrontend();
    ACS_LOG(LM_FULL_INFO,"CCommandLine::setEnabled()",
            (LM_NOTICE,"SKARAB_FEEDS_ENABLED first=%ld second=%ld inputs=%ld",
             static_cast<long>(en[0]),static_cast<long>(en[1]),m_inputsNumber));
}

void CCommandLine::selectInputs(SkarabControl::FeedSelection selection)
{
    m_selection = selection;
    m_inputsNumber = selection.inputs(m_configuredInputs);
    m_sectionsNumber = m_stokes ? m_inputsNumber / 2 : m_inputsNumber;
    m_calibration.revoke();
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
    try {
        sendBackendCommand(Command::setIntegration(integration));
    } catch (...) {
        m_verifySetup = true;
        throw;
    }
    try {
        refreshIntegration(integration);
    } catch (...) {
        // The FPGA may have changed even if the readback was lost.
        invalidateConfiguration();
        throw;
    }
}

void CCommandLine::refreshIntegration(long requested, unsigned long limitUs)
{
    if (m_channel.legacySimulator()) {
        // The DISCOS 1.2 simulator does not report the FPGA accumulator.
        m_requestedMs = requested ? requested : DEFAULT_INTEGRATION;
        m_integration = m_requestedMs;
        m_effectiveSeconds = 0;
        ACS_LOG(LM_FULL_INFO, "CCommandLine::refreshIntegration()",
                (LM_INFO, "SKARAB_SIMULATED_INTEGRATION_MS=%ld", m_integration));
        return;
    }
    const auto reply = sendBackendCommand(Command::getIntegration(), limitUs);
    const long ms = SkarabControl::integrationMs(reply.accumulations, reply.seconds, m_bandWidth[0], m_bins[0]);
    const double count = (requested / 1000.0) * m_bandWidth[0] * 1e6 / m_bins[0];
    if (!ms || (requested && reply.accumulations != static_cast<unsigned long>(count))) {
        ACS_LOG(LM_FULL_INFO, "CCommandLine::refreshIntegration()",
                (LM_ERROR, "SKARAB_INVALID_INTEGRATION_REPLY requested_ms=%ld acc_len=%lu seconds=%.12f",
                 requested, static_cast<unsigned long>(reply.accumulations), reply.seconds));
        _THROW_EXCPT(BackendsErrors::MalformedAnswerExImpl, "CCommandLine::refreshIntegration()");
    }
    const bool changed = m_effectiveSeconds != reply.seconds;
    if (changed && m_state.transferring()) {
        invalidateConfiguration();
        _THROW_EXCPT(BackendsErrors::ConfigurationErrorExImpl, "CCommandLine::refreshIntegration()");
    }
    if (requested || changed) {
        m_requestedMs = requested;
        m_effectiveSeconds = reply.seconds;
        m_integration = ms;
        ACS_LOG(LM_FULL_INFO, "CCommandLine::refreshIntegration()",
                (LM_NOTICE, "SKARAB_INTEGRATION_MS=%ld requested_ms=%ld effective_ms=%.9f acc_len=%lu",
                 ms, m_requestedMs, m_effectiveSeconds * 1000, static_cast<unsigned long>(reply.accumulations)));
    }
}

void CCommandLine::logDdcOffset()
{
    if (m_bandWidth[0] == 1400 || m_channel.legacySimulator()) return;
    // The reported residual is before the firmware's optional DDS correction.
    // Subtracting it from the nominal IF would apply a second correction.
    const auto reply = sendBackendCommand(Message(REQUEST, "get-ddcoffset"));
    ACS_LOG(LM_FULL_INFO, "CCommandLine::logDdcOffset()",
            (LM_INFO, "SKARAB_DDC nominal_start_MHz=%.9f residual_MHz=%.12f",
             m_frequency[0], reply.ddcOffsetMHz));
}

void CCommandLine::getAttenuation(ACS::doubleSeq& att)
{
    AUTO_TRACE("CCommandLine::getAttenuation()");
    if (m_med && m_inputsNumber && !m_levelsValid) {
        _EXCPT(ComponentErrors::OperationErrorExImpl, impl, "CCommandLine::getAttenuation()");
        impl.setReason("DIMED attenuation unknown, refresh required");
        throw impl;
    }
    att.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        att[i]=m_attenuation[m_selection.physical(i)];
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
    if (m_SkarabInitialized && !m_channel.legacySimulator() && reply.acquiring != m_state.enabledSession) {
        _IRA_LOGFILTER_LOG(LM_ERROR, "CCommandLine::refreshStatus()", "SKARAB_SESSION_MISMATCH");
        invalidateConfiguration();
    }
    if (m_state.dataError || m_state.selectionUnknown) m_calibration.reset();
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
            return;
        }
        verifyReceiver();
        verifyFrontend(limitUs);
        if (!m_channel.legacySimulator()) refreshIntegration(0, limitUs);
        if (!m_state.transferring()) loadAttenuations();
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

void CCommandLine::getTsys(ACS::doubleSeq& tsys)
{
    if (m_calibration.populated()) {
        requireInitialized();
        verifyReceiver();
    }
    m_calibration.temperatures(m_selection, m_inputsNumber, tsys);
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
        feed[i]=m_selection.feed(i);
    }
}

void CCommandLine::getFeedAttr(ACS::longSeq& feed) const
{
    feed.length(m_sectionsNumber);
    for (int i=0;i<m_sectionsNumber;i++) {
        feed[i] = m_selection.feed(firstInput(i));
    }
}

void CCommandLine::getIFs(ACS::longSeq& ifs) const
{
    ifs.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        ifs[i]=m_selection.chain(i);
    }
}

void CCommandLine::getInputSection(ACS::longSeq& inpSection) const
{
    inpSection.length(m_inputsNumber);
    for (int i=0;i<m_inputsNumber;i++) {
        inpSection[i]=m_selection.section(i, m_stokes);
    }
}

void CCommandLine::getBandWidth(ACS::doubleSeq& bw)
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
    bkd.beams=m_inputsNumber / 2;
    bkd.integration=m_integration;
    bkd.sampleSize=SAMPLESIZE;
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
        section.feed = m_selection.feed(first);
        section.polarization = m_stokes ? Backends::BKND_FULL_STOKES : m_polarization[i];
        section.IF[0] = m_selection.chain(first);
        section.attenuation[0] = m_attenuation[m_selection.physical(first)];
        section.IF[1] = m_stokes ? m_selection.chain(first + 1) : 0;
        section.attenuation[1] = m_stokes ? m_attenuation[m_selection.physical(first + 1)] : 0.0;
    }
}

void CCommandLine::saveTsys(const ACS::doubleSeq& tsys,const ACS::doubleSeq& ratio)
{
    // IDL declares no application exception. Reject atomically and fail
    // closed at the pointing boundary, where TXError is available.
    bool usable = m_SkarabInitialized && !m_state.selectionUnknown && !m_verifySetup &&
                  m_state.transfer != Transfer::Sampling;
    if (usable) {
        try {
            verifyReceiver();
            verifyFrontend();
        } catch (ACSErr::ACSbaseExImpl&) {
            usable = false;
        }
    }
    if (!usable || !m_calibration.save(m_selection, m_inputsNumber, tsys, ratio)) {
        m_calibration.reset();
        ACS_LOG(LM_FULL_INFO, "CCommandLine::saveTsys()", (LM_ERROR, "SKARAB_INVALID_CALIBRATION inputs=%ld", m_inputsNumber));
        return;
    }
    for (long i = 0; i < m_inputsNumber; ++i) {
        const long physical = m_selection.physical(i);
        if (!m_confirmed[physical]) m_calibration.invalidate(physical);
        if (!m_calibration.valid(physical)) {
            ACS_LOG(LM_FULL_INFO, "CCommandLine::saveTsys()",
                    (LM_WARNING, "SKARAB_UNCALIBRATED feed=%ld IF=%ld", physical / 2, physical % 2));
        }
    }
    ACS_LOG(LM_FULL_INFO, "CCommandLine::saveTsys()", (LM_NOTICE, "SKARAB_TSYS_UPDATED inputs=%ld", m_inputsNumber));
}

SkarabControl::PointingScale CCommandLine::prepareScale()
{
    auto scale = m_calibration.prepare(m_selection, m_stokes);
    scale.context = frontendContext();
    return scale;
}

void CCommandLine::verifyPointing()
{
    requireSuspended();
    requireInitialized();
    verifyReceiver();
    loadAttenuations();
}

void CCommandLine::invalidateConfiguration()
{
    m_calibration.reset();
    m_SkarabInitialized = false;
    m_activeSetup.clear();
    m_state.enabledSession = false;
    m_state.selectionUnknown = false;
    m_verifySetup = false;
    m_sectionsNumber = m_inputsNumber = m_configuredInputs = 0;
    m_integration = m_requestedMs = 0;
    m_effectiveSeconds = 0;
    m_levelsValid = false;
    m_customFrequency = false;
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
    const bool refresh = m_SkarabInitialized && m_verifySetup;
    if (refresh) refreshStatus(true);
    checkInitialized(allowReselection);
    if (!refresh && !m_state.selectionUnknown) verifyFrontend();
}

void CCommandLine::checkInitialized(bool allowReselection) const
{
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
    if (command == "status" || command == "get-configuration" || command == "get-integration")
        m_calibration.reset();
    if (!m_channel.connected()) {
        m_calibration.reset();
        m_state.connectionLost();
        // Only the 1.2 simulator cannot confirm a manual IF on reconnect.
        if (m_customFrequency && m_channel.legacySimulator()) {
            invalidateConfiguration();
            _IRA_LOGFILTER_LOG(LM_WARNING, routine, "SKARAB_CUSTOM_IF_REQUIRES_INITIALIZE");
        }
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
        const bool legacy = m_channel.legacySimulator();
        m_channel.openControl((const char*)m_configuration->getAddress(), m_configuration->getPort(),
                              limitUs ? std::min(connect, limitUs) : connect,
                              limitUs ? std::min(greeting, limitUs) : greeting);
        if (legacy != m_channel.legacySimulator() && m_SkarabInitialized) invalidateConfiguration();
    } catch (const SkarabControl::Error& ex) {
        reportCommandError("CCommandLine::openChannel()", "connect/probe", ex);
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
    m_calSwitchingEnabled = setup.calSwitchEnabled;
    // The catalog has one row per ADC input, including in Full Stokes.
    // selectInputs builds the logical section and feed mapping afterwards.
    for (long i = 0; i < setup.sections; ++i) {
        // Preserve the electrical IF order even for XXP, whose IF0 is RCP.
        m_polarization[i] = m_recstr.Compare("XXP") == 0 && !m_stokes
            ? (i == 0 ? Backends::BKND_RCP : Backends::BKND_LCP) : setup.polarizations[i];
        m_confirmed[i] = false;
        m_attenuation[i] = setup.attenuation;
        m_bandWidth[i] = setup.bandWidth;
        m_bins[i] = setup.bins;
        m_sampleRate[i] = sampleRate;
        m_frequency[i] = start;
    }
}
