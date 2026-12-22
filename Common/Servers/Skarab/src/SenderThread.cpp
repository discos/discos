// $Id: SenderThread.cpp,v 1.2 2011-05-12 14:14:31 c.migoni Exp $

#include "SkarabImpl.h"
#include "BackendState.h"
#include <DiscosBackendProtocol>
#include "SenderThread.h"
#include <LogFilter.h>
#include <Definitions.h>
#include <ace/SOCK_Connector.h>
#include <chrono>
#include <cmath>
#include <sstream>
#include <locale>

_IRA_LOGFILTER_IMPORT;

namespace {
const std::chrono::microseconds pointingTimeoutUs(250000);
const ACE_Time_Value pointingTimeout(0, pointingTimeoutUs.count());

DiscosBackend::Message readPointingReply(ACE_SOCK_Stream& socket)
{
	const auto deadline = std::chrono::steady_clock::now() + pointingTimeoutUs;
	std::string line;
	char byte;
	while (line.size() < RECBUFFERSIZE) {
		const auto remainingUs = std::chrono::duration_cast<std::chrono::microseconds>(deadline - std::chrono::steady_clock::now());
		const ACE_Time_Value remaining(0, remainingUs.count());
		if (remainingUs.count() <= 0 || socket.recv(&byte, 1, &remaining) != 1) {
			throw std::runtime_error("Timeout or disconnected while reading the SKARAB reply");
		}
		line += byte;
		if (byte == '\n') {
			if (line.size() < 2 || line[line.size() - 2] != '\r') {
				throw std::runtime_error("Invalid SKARAB reply terminator");
			}
			return DiscosBackend::Message(line.substr(0, line.size() - 1), true);
		}
	}
	throw std::runtime_error("SKARAB reply exceeds the maximum length");
}

template <typename T>
bool parseSampleField(const std::string& field, T& value)
{
	std::istringstream input(field);
	input.imbue(std::locale::classic());
	return (input >> value) && (input >> std::ws).eof();
}
}

CSenderThread::CSenderThread(const ACE_CString& name,TSenderParameter  *par,
			const ACS::TimeInterval& responseTime,const ACS::TimeInterval& sleepTime) : ACS::Thread(name,responseTime,sleepTime),
    m_sender(par->sender), m_configuration(par->configuration),
    m_pointingFeed(0), m_pointingActive(false), m_pointingStartTime(0), m_lastPointingTime(0)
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

void CSenderThread::preparePointing(const Backends::TMainHeader& header, const Backends::TSectionHeader* sections)
{
	std::lock_guard<std::mutex> lock(m_pointingMutex);
	if (header.sections <= 0 || header.sections > MAX_SECTION_NUMBER) {
		throw std::runtime_error("Configure at least one SKARAB section before pointing");
	}

	// Match the frontend default. If an explicit selection excludes feed 0,
	// use the first selected feed, preserving the order of its sections.
	long feed = sections[0].feed;
	for (long i = 0; i < header.sections; ++i) {
		if (sections[i].feed == 0) {
			feed = 0;
			break;
		}
	}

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
			if (ifIndex < 0 || ifIndex >= 2) {
				throw std::runtime_error("Invalid IF in the SKARAB section header");
			}
			ifs.push_back(ifIndex);
		}
		selected[pointing.sections] = section;
		selected[pointing.sections].id = pointing.sections;
		++pointing.sections;
	}
	const size_t sectionBytes = pointing.sections * sizeof(*selected);
	std::vector<char> pointingHeader(sizeof(pointing) + sectionBytes);
	memcpy(pointingHeader.data(), &pointing, sizeof(pointing));
	memcpy(pointingHeader.data() + sizeof(pointing), selected, sectionBytes);

	m_sender->getSender()->startSend(FLOW_NUMBER, pointingHeader.data(), pointingHeader.size());
	m_pointingFeed = feed;
	m_pointingIFs.swap(ifs);
	ACS_LOG(LM_FULL_INFO, "CSenderThread::preparePointing()",
	        (LM_NOTICE, "SKARAB_POINTING_FEED feed=%ld sections=%ld", feed, static_cast<long>(pointing.sections)));
}

void CSenderThread::startPointing(ACS::Time startTime)
{
	std::lock_guard<std::mutex> lock(m_pointingMutex);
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
	if (m_pointingSocket.get_handle() == ACE_INVALID_HANDLE) {
		const ACE_INET_Addr address(m_configuration->getPort(), (const char*)m_configuration->getAddress());
		ACE_SOCK_Connector connector;
		if (connector.connect(m_pointingSocket, address, &pointingTimeout) == -1) {
			throw std::runtime_error("Cannot connect to the SKARAB pointing socket");
		}
		DiscosBackend::Message greeting = readPointingReply(m_pointingSocket);
		if (!greeting.is_valid_reply_for(DiscosBackend::Command::version()) || !greeting.is_success_reply()) {
			throw std::runtime_error("Invalid SKARAB protocol greeting");
		}
	}

	DiscosBackend::Message request = DiscosBackend::Command::getCalibrationData(m_pointingFeed);
	const std::string line = request.toString(true);
	const ACS::Time requestedAt = IRA::CIRATools::getACSTime();
	if (m_pointingSocket.send_n(line.data(), line.size(), &pointingTimeout) != static_cast<ssize_t>(line.size())) {
		throw std::runtime_error("Cannot request a SKARAB pointing sample");
	}
	DiscosBackend::Message reply = readPointingReply(m_pointingSocket);
	const ACS::Time receivedAt = IRA::CIRATools::getACSTime();
	const std::vector<std::string> fields = reply.get_arguments();
	if (!reply.is_valid_reply_for(request) || !reply.is_success_reply()) {
		throw std::runtime_error(fields.empty() ? "SKARAB rejected get-calibration-data" : fields[0]);
	}

	if (fields.size() != 2 && fields.size() != 3) {
		throw std::runtime_error("SKARAB get-calibration-data: expected IF0,IF1 with an optional leading timestamp, received " +
		                         std::to_string(fields.size()) + " fields");
	}

	const bool hasTimestamp = fields.size() == 3;
	const size_t firstPower = hasTimestamp ? 1 : 0;
	for (size_t input = 0; input < 2; ++input) {
		const std::string& field = fields[firstPower + input];
		if (!parseSampleField(field, power[input]) || !std::isfinite(power[input]) || power[input] < 0) {
			throw std::runtime_error("SKARAB get-calibration-data: invalid IF" +
			                         std::to_string(input) + " power: " + field);
		}
	}
	if (!hasTimestamp) {
		return (requestedAt + receivedAt) / 2;
	}

	ACS::Time unixTicks = 0;
	if (fields[0].empty() || fields[0].find_first_not_of("0123456789") != std::string::npos ||
		!parseSampleField(fields[0], unixTicks) || !SkarabControl::validUnixTime(unixTicks, ACSTIME2UNIXEPOCHOFFSET)) {
		throw std::runtime_error("SKARAB get-calibration-data: invalid Unix timestamp (100 ns ticks): " + fields[0]);
	}
	return unixTicks + ACSTIME2UNIXEPOCHOFFSET;
}

void CSenderThread::pollPointing()
{
	std::lock_guard<std::mutex> lock(m_pointingMutex);
	if (!m_pointingActive || IRA::CIRATools::getACSTime() < m_pointingStartTime) {
		return;
	}
	try {
		double power[2];
		const ACS::Time time = readPointingSample(power);
		const ACS::Time now = IRA::CIRATools::getACSTime();
		if (!m_pointingActive || time <= m_lastPointingTime) {
			return;
		}
		if (time < m_pointingStartTime) {
			if (m_pointingStartTime - time > static_cast<ACS::Time>(pointingTimeoutUs.count() * 10)) {
				throw std::runtime_error("SKARAB calibration timestamp predates the subscan");
			}
			return;
		}
		if (time > now + pointingTimeoutUs.count() * 10) {
			throw std::runtime_error("SKARAB pointing timestamp is ahead of the DISCOS clock");
		}
		Backends::TDumpHeader header = {};
		header.time = time;
		header.dumpSize = m_pointingIFs.size() * sizeof(double);
		ACE_Message_Block dump(sizeof(header) + header.dumpSize);
		dump.copy(reinterpret_cast<const char*>(&header), sizeof(header));
		for (const long ifIndex : m_pointingIFs) {
			dump.copy(reinterpret_cast<const char*>(&power[ifIndex]), sizeof(double));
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
