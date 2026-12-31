// $Id: SenderThread.cpp,v 1.2 2011-05-12 14:14:31 c.migoni Exp $

#include "SkarabImpl.h"
#include "BackendState.h"
#include <DiscosBackendProtocol>
#include "SenderThread.h"
#include <LogFilter.h>
#include <Definitions.h>
#include <stdexcept>

_IRA_LOGFILTER_IMPORT;

namespace {
const unsigned long pointingTimeoutUs = 250000;
}

CSenderThread::CSenderThread(const ACE_CString& name,TSenderParameter  *par,
			const ACS::TimeInterval& responseTime,const ACS::TimeInterval& sleepTime) : ACS::Thread(name,responseTime,sleepTime),
    m_sender(par->sender), m_configuration(par->configuration),
    m_pointingActive(false), m_pointingStartTime(0), m_lastPointingTime(0)
{
    AUTO_TRACE("CSenderThread::CSenderThread()");
}

CSenderThread::~CSenderThread()
{
    AUTO_TRACE("CSenderThread::~CSenderThread()");
    stopPointing();
}

void CSenderThread::onStart()
{
	AUTO_TRACE("CSenderThread::onStart()");
}

void CSenderThread::onStop()
{
	 AUTO_TRACE("CSenderThread::onStop()");
}

void CSenderThread::runLoop()
{
	if (m_pointingActive) {
		pollPointing();
		return;
	}
	// External FITS acquisition uses NO_DATA and has no BulkData reader.
}

void CSenderThread::preparePointing(const Backends::TMainHeader& header, const Backends::TSectionHeader* sections,
                                    const SkarabControl::PointingScale& scale)
{
	std::lock_guard<std::mutex> lock(m_pointingMutex);
	if (header.sections <= 0 || header.sections > MAX_SECTION_NUMBER) {
		throw std::runtime_error("Configure at least one SKARAB section before pointing");
	}

	const long feed = scale.feed;
	if (!scale.valid()) throw std::runtime_error("Missing pointing calibration");

	// Only the CalibrationTool stream is reduced. Keep its header and the
	// IF list used by pollPointing in exactly the same order.
	Backends::TMainHeader pointing = header;
	pointing.beams = 1;
	pointing.sections = 0;
	Backends::TSectionHeader selected[MAX_SECTION_NUMBER];
	std::vector<long> ifs;
	for (long i = 0; i < header.sections; ++i) {
		const Backends::TSectionHeader& section = sections[i];
		if (section.feed != feed) continue;
		if (section.inputs < 1 || section.inputs > 2) {
			throw std::runtime_error("Invalid input count in the SKARAB section header");
		}
		for (long input = 0; input < section.inputs; ++input) {
			const long ifIndex = section.IF[input];
			if (!scale.has(ifIndex)) {
				throw std::runtime_error("Invalid or uncalibrated IF in the SKARAB section header");
			}
			ifs.push_back(ifIndex);
		}
		selected[pointing.sections] = section;
		selected[pointing.sections].id = pointing.sections;
		++pointing.sections;
	}
	if (ifs.empty()) throw std::runtime_error("Pointing feed absent from SKARAB header");
	const size_t sectionBytes = pointing.sections * sizeof(*selected);
	std::vector<char> pointingHeader(sizeof(pointing) + sectionBytes);
	memcpy(pointingHeader.data(), &pointing, sizeof(pointing));
	memcpy(pointingHeader.data() + sizeof(pointing), selected, sectionBytes);

	m_sender->getSender()->startSend(FLOW_NUMBER, pointingHeader.data(), pointingHeader.size());
	m_scale = scale;
	m_pointingIFs.swap(ifs);
	ACS_LOG(LM_FULL_INFO, "CSenderThread::preparePointing()",
	        (LM_NOTICE, "SKARAB_POINTING_FEED feed=%ld sections=%ld", feed, static_cast<long>(pointing.sections)));
}

void CSenderThread::startPointing(ACS::Time startTime)
{
	std::lock_guard<std::mutex> lock(m_pointingMutex);
	if (!m_scale.valid()) throw std::runtime_error("Expired pointing calibration. Repeat Tsys and sendHeader");
	m_pointingStartTime = startTime ? startTime : IRA::CIRATools::getACSTime();
	m_lastPointingTime = 0;
	m_pointingActive = true;
}

void CSenderThread::stopPointing()
{
	m_pointingActive = false;
	std::lock_guard<std::mutex> lock(m_pointingMutex);
	m_pointingSocket.close();
}

ACS::Time CSenderThread::readPointingSample(double (&power)[2])
{
    if (!m_pointingSocket.connected()) {
        try {
            m_pointingSocket.open((const char*)m_configuration->getAddress(), m_configuration->getPort(),
                                  pointingTimeoutUs, pointingTimeoutUs);
            m_pointingSocket.verifyContext(m_scale.context, pointingTimeoutUs);
        } catch (...) {
            m_scale.expire();
            m_pointingActive = false;
            throw;
        }
    }
    const ACS::Time before = IRA::CIRATools::getACSTime();
    const auto reply = m_pointingSocket.exchange(DiscosBackend::Command::getCalibrationData(m_scale.feed),
                                                 pointingTimeoutUs);
    const ACS::Time after = IRA::CIRATools::getACSTime();
    for (size_t i = 0; i < 2; ++i) power[i] = reply.samples.at(i);
    if (m_pointingSocket.legacySimulator()) return (before + after) / 2;
    if (!SkarabControl::validUnixTime(reply.unixTicks, ACSTIME2UNIXEPOCHOFFSET))
        throw std::runtime_error("Invalid SKARAB pointing timestamp");
    return reply.unixTicks + ACSTIME2UNIXEPOCHOFFSET;
}

void CSenderThread::pollPointing()
{
	std::lock_guard<std::mutex> lock(m_pointingMutex);
	if (!m_pointingActive || IRA::CIRATools::getACSTime() < m_pointingStartTime) {
		return;
	}
	try {
		if (!m_scale.valid()) {
			m_pointingActive = false;
			throw std::runtime_error("SKARAB pointing stopped: calibration invalidated");
		}
		double power[2];
		const ACS::Time time = readPointingSample(power);
		const ACS::Time now = IRA::CIRATools::getACSTime();
		if (!m_pointingActive || time <= m_lastPointingTime) {
			return;
		}
		if (time < m_pointingStartTime) {
			if (m_pointingStartTime - time > static_cast<ACS::Time>(pointingTimeoutUs * 10)) {
				throw std::runtime_error("SKARAB calibration timestamp predates the subscan");
			}
			return;
		}
		if (time > now + pointingTimeoutUs * 10) {
			throw std::runtime_error("SKARAB pointing timestamp is ahead of the DISCOS clock");
		}
		Backends::TDumpHeader header = {};
		header.time = time;
		header.dumpSize = m_pointingIFs.size() * sizeof(double);
		ACE_Message_Block dump(sizeof(header) + header.dumpSize);
		dump.copy(reinterpret_cast<const char*>(&header), sizeof(header));
		for (const long ifIndex : m_pointingIFs) {
			const double kelvin = m_scale.kelvin(ifIndex, power[ifIndex]);
			dump.copy(reinterpret_cast<const char*>(&kelvin), sizeof(double));
		}
		m_sender->getSender()->sendData(FLOW_NUMBER, &dump);
		m_lastPointingTime = time;
	}
	catch (const std::exception& ex) {
		m_pointingSocket.close();
		_IRA_LOGFILTER_LOG(LM_WARNING, "CSenderThread::pollPointing()", ex.what());
	}
	catch (...) {
		_IRA_LOGFILTER_LOG(LM_WARNING, "CSenderThread::pollPointing()", "SKARAB_POINTING_PUBLISH_FAILED");
	}
}
