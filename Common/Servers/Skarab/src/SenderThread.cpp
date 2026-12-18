// $Id: SenderThread.cpp,v 1.2 2011-05-12 14:14:31 c.migoni Exp $

#include "SkarabImpl.h"
#include "CommandLine.h"
#include "SenderThread.h"
#include <LogFilter.h>
#include <Definitions.h>
#include <ace/SOCK_Connector.h>
#include <chrono>
#include <cmath>
#include <limits>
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
	m_pointingFeed(0), m_pointingActive(false), m_pointingStartTime(0), m_lastPointingTime(0)
{
	AUTO_TRACE("CSenderThread::CSenderThread()");
	m_sender=par->sender;
	m_commandLine=par->command;
	m_configuration=par->configuration;
	//m_dataLine=par->dataLine;
	m_isConnected=false;
	m_inputBuffer=new BYTE[DATABUFFERSIZE];
	m_tempBuffer=new BYTE[DATABUFFERSIZE*2];
	m_tempBufferPointer=0;
	m_zeroBuffer=new DWORD[MAX_SECTION_NUMBER];
	m_KCountsRatio.length(MAX_SECTION_NUMBER);
	for (int i=0;i<MAX_SECTION_NUMBER;i++) {
		m_zeroBuffer[i]=0;
		m_KCountsRatio[i]=1.0;
	}
	clearIntegration(m_tpi);
	clearIntegration(m_cal);
	m_lastReceiveEpoch.reset();
	m_stop=m_go=m_sending=false;
	//m_immediateStart=false;
}

CSenderThread::~CSenderThread()
{
	AUTO_TRACE("CSenderThread::~CSenderThread()");
	stopPointing();
	if (m_inputBuffer) delete[] m_inputBuffer;
	if (m_tempBuffer) delete[] m_tempBuffer;
	if (m_zeroBuffer) delete[] m_zeroBuffer;
}

void CSenderThread::onStart()
{
	AUTO_TRACE("CSenderThread::onStart()");
}

void CSenderThread::onStop()
{
	 AUTO_TRACE("CSenderThread::onStop()");
}

void CSenderThread::closeSocket()
{
	IRA::CError err;
	m_isConnected=false;
	m_stop=true;
	m_backendSock.Close(err);
}
 
void CSenderThread::runLoop()
{
	if (m_pointingActive) {
		pollPointing();
		return;
	}
	if (!m_go) {
		return;
	}
	IRA::CError err;
	IRA::CSecAreaResourceWrapper<CCommandLine> cmd=m_commandLine->Get();
	if (cmd->m_reiniting) {
		cmd->m_reiniting=false;
		closeSocket();
		cmd->clearStatusField(CCommandLine::DATALINERROR);
		cmd->clearStatusField(CCommandLine::SAMPLING);
		return;
	}
	cmd.Release();
	/* DO NOTHING
	//the thread starts to listen to the socket for incoming connections to
	if (!m_isConnected) {
		res=m_dataLine->Accept(err,m_backendSock);
		if (res==IRA::CSocket::WOULDBLOCK) {
			// do nothing...exit the run loop until the next iteration
		}
		else if (res==IRA::CSocket::FAIL) {
			_EXCPT_FROM_ERROR(ComponentErrors::IRALibraryResourceExImpl,dummy,err);
			dummy.setCode(err.getErrorCode());
			dummy.setDescription((const char*)err.getDescription());
			IRA::CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
			line->setStatusField(CCommandLine::DATALINERROR);
			_IRA_LOGFILTER_LOG_EXCEPTION(dummy,LM_WARNING); //log as warn because this is the thread and no client is aware of that
		}
		else {
			m_isConnected=true;  // the conneciton has been enstablished
			IRA::CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
			line->clearStatusField(CCommandLine::DATALINERROR);
			ACS_LOG(LM_FULL_INFO,"CCSenderThread::runLoop()",(LM_INFO,"BACKEND_CONNECTED_TO_DATA_LINE"));
			initTransfer();
		}
	}
	else { //already connected...then try a new data reception
		res=m_backendSock.Receive(err,m_inputBuffer,DATABUFFERSIZE);
		if (res==0) { // backend disconnected...propably as a consequence of a terminate data transmission command.
			// gets the access to the 
			IRA::CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
			line->clearStatusField(CCommandLine::DATALINERROR);
			line->clearStatusField(CCommandLine::SAMPLING);
			closeSocket();
			ACS_LOG(LM_FULL_INFO,"CCSenderThread::runLoop()",(LM_INFO,"DISCONNECTED"));
		}
		else if (res==IRA::CSocket::FAIL) { //error during receive !!!!
			_EXCPT_FROM_ERROR(ComponentErrors::IRALibraryResourceExImpl,dummy,err);
			dummy.setCode(err.getErrorCode());
			dummy.setDescription((const char*)err.getDescription());
			IRA::CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
			line->setStatusField(CCommandLine::DATALINERROR);
			_IRA_LOGFILTER_LOG_EXCEPTION(dummy,LM_WARNING);
		}
		else if (res==IRA::CSocket::WOULDBLOCK) { //nothing to read
			TIMEVALUE now;
			IRA::CIRATools::getTime(now);
			if (IRA::CIRATools::timeDifference(now,m_lastReceiveEpoch)>2000000) { // if the last data reception is more than two seconds old
				IRA::CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
				line->clearStatusField(CCommandLine::SAMPLING);
			} 
		}
		else { // receive was ok and res is the number of bytes that are read
        
			long *boards;
			long sectionNumber;
			IRA::CIRATools::getTime(m_lastReceiveEpoch);
			IRA::CSecAreaResourceWrapper<CCommandLine> line=m_commandLine->Get();
			boards=line->boardsMapping();
			sectionNumber=line->sectionNumber();
			line->setStatusField(CCommandLine::SAMPLING);
			line->clearStatusField(CCommandLine::DATALINERROR);
			line->getKCRatio(m_KCountsRatio); // get the K/C ratio
			//processData((DWORD)res,sectionNumber,boards);
			processData(1,sectionNumber,boards);
		//}
	//}
	if (m_stop) { // we were asked to stop the data transfer.....
		m_go=false;
		m_stop=false;
		try {
			#ifndef BKD_DEBUG
			if (m_sending) {
				m_sender->getSender()->stopSend(FLOW_NUMBER);
			}
			#endif
			m_sending=false;
		}
		catch (AVStopSendErrorExImpl& ex) {
			_ADD_BACKTRACE(BackendsErrors::TXErrorExImpl,impl,ex,"CSenderThread::runLoop()");
			impl.setDetails("stop message could not be sent");
			_IRA_LOGFILTER_LOG_EXCEPTION(impl,LM_ERROR);
		}
		catch (...) {
			_EXCPT(ComponentErrors::UnexpectedExImpl,impl,"CSenderThread::runLoop()");
			_IRA_LOGFILTER_LOG_EXCEPTION(impl,LM_ERROR);
		}
	}
    */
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
		!parseSampleField(fields[0], unixTicks) || unixTicks == 0 ||
		unixTicks > std::numeric_limits<ACS::Time>::max() - ACSTIME2UNIXEPOCHOFFSET) {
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

void CSenderThread::saveDataHeader(Backends::TMainHeader* mH,Backends::TSectionHeader* cH)
{
	m_dataHeader.channels=mH->sections;
	m_dataHeader.integration=mH->integration;
	for (int j=0;j<m_dataHeader.channels;j++) {
		m_dataHeader.id[j]=cH[j].id;
	}
	m_dataHeader.sampleRate=cH[0].sampleRate; // should be the same for all the channels.....       
	m_dataHeader.sampleSize=mH->sampleSize;
	//m_dataHeader.normalization=round(m_dataHeader.sampleRate*double(m_dataHeader.integration*1000)); // integration from milli to microseconds
	m_dataHeader.normalization=(1.0/m_dataHeader.sampleRate)/1000.0;
}

void CSenderThread::saveStartTime(const ACS::Time& time)
{
	/*if (time!=0) {*/
		m_startTime.value(time);
		/*m_immediateStart=false;
	} 
	else {
		m_immediateStart=true;
	}*/
}

/*void CSenderThread::setKelvinCountsRatio(const ACS::doubleSeq& ratio)
{
	for (unsigned i=0;i<ratio.length();i++) {
		m_KCountsRatio[i]=ratio[i];
	}
}*/

void CSenderThread::saveZero(DWORD *zeros)
{
	for (int i=0;i<MAX_SECTION_NUMBER;i++) {
		m_zeroBuffer[i]=zeros[i];
	}
}

void CSenderThread::processData(DWORD dataSize,const long& sectionNumber,long *boards)
{
    /*
	BYTE *currentPointer;
	//DWORD *data;
	DWORD data[MAX_SECTION_NUMBER];
	WORD counter;
	WORD status;
	TIMEVALUE sampleTime;
	DWORD bufferCounter=0;
	memcpy(m_tempBuffer+m_tempBufferPointer,m_inputBuffer,dataSize);
	m_tempBufferPointer+=dataSize;
	currentPointer=m_tempBuffer;
	while (bufferCounter+m_configuration->getDataBufferSize()<=m_tempBufferPointer) {
        printf("after while\n");
		currentPointer=m_tempBuffer+bufferCounter;
		CProtocol::decodeData(currentPointer,m_dataHeader.sampleRate,m_previousStatus,m_previousCounter,sampleTime,counter,status,data,sectionNumber,boards);
		bufferCounter+=m_configuration->getDataBufferSize();
		if (!CProtocol::isNewStream(m_previousStatus,m_previousCounter,counter)) { //the first sample is discarded
            printf("before if m_startTime\n");
			if  (m_startTime<=sampleTime.value()) || (m_immediateStart)) { //if the start time is elapsed than start processing
                printf("after if m_startTime\n");
				for (int i=0;i<MAX_SECTION_NUMBER;i++) { // subtract the zero level
					if (data[i]>m_zeroBuffer[i]) {
						data[i]-=m_zeroBuffer[i];
					}
					else {
						data[i]=0;
					}
				}
				if (CProtocol::isCal(m_previousStatus)) { // the sample is a calibration diode on
					computeSample(m_cal,sampleTime,data,true);
				}
				if (CProtocol::isTpi(m_previousStatus)) { // the sample is a normal tpi measure
					computeSample(m_tpi,sampleTime,data,false);
				}
			}
		}
		else {
			clearIntegration(m_tpi);
			clearIntegration(m_cal);
			ACS_LOG(LM_FULL_INFO,"CCSenderThread::processData()",(LM_INFO,"STREAM_STARTED"));
		}
		m_previousStatus=status; // the current status refers to the next sample
		m_previousCounter=counter;
	}
	if (bufferCounter>0) {
		m_tempBufferPointer-=bufferCounter;
		memcpy(m_tempBuffer,m_tempBuffer+bufferCounter,m_tempBufferPointer);
	}
    */
}

void CSenderThread::initTransfer()
{
	clearIntegration(m_tpi);
	clearIntegration(m_cal);
	m_previousStatus=0;
	m_previousCounter=0;
}

void CSenderThread::clearIntegration(TSampleRecord& samp)
{
	samp.started=false;
	for (int i=0;i<MAX_SECTION_NUMBER;i++) samp.tpi[i]=0;
	samp.start.reset();
	samp.counts=0;
	samp.accumulations=0;
}

void CSenderThread::computeSample(TSampleRecord& samp,TIMEVALUE& sampleTime,DWORD *data,bool isCal)
{
	if (!samp.started) { // if the integration is not started yet
		double accTemp;
		IRA::CIRATools::timeCopy(samp.start,sampleTime); //save the start time
		samp.started=true; // mark the integration started;
		accTemp=(double)m_dataHeader.integration*1000.0*m_dataHeader.sampleRate;
		samp.accumulations=(DWORD)round(accTemp); //computes the number of integrations
		if (samp.accumulations<1) samp.accumulations=1; //at least one accumulation is needed
	}
	for (int i=0;i<MAX_SECTION_NUMBER;i++) { // computes the new data....
		samp.tpi[i]+=(SAMPLETYPE)(double(data[i])/(m_dataHeader.normalization*(double)samp.accumulations));
	}
	samp.counts++; //increase the number of accumulations
	if (samp.counts==samp.accumulations) { // if the required number of accumulations is reached.....
		// computes the mean time
		ACS::Time diff=samp.start.value().value+(sampleTime.value().value-samp.start.value().value)/2;
		samp.start.value(diff);
		// now send the data		
		SAMPLETYPE sample[MAX_SECTION_NUMBER];
		double  tsys[MAX_SECTION_NUMBER],allTsys[MAX_SECTION_NUMBER];
		Backends::TDumpHeader hd;
		//TDumpRecord *buffer=(TDumpRecord *)new char[sizeof(TDumprecord)];
		//char buffer[sizeof(SAMPLETYPE)*MAX_INPUT_NUMBER+sizeof(Backends::TDumpHeader)];
		hd.calOn=isCal;
		hd.time=samp.start.value().value;
		hd.dumpSize=m_dataHeader.sampleSize*m_dataHeader.channels; // add data size.
		hd.dumpSize+=sizeof(double)*m_dataHeader.channels; // add data size required for tsys trasmission
		ACE_Message_Block buffer(hd.dumpSize+sizeof(Backends::TDumpHeader));
        printf("after ACE\n");
		//memcpy(buffer,&hd,sizeof(Backends::TDumpHeader));
		for (long jj=0;jj<MAX_SECTION_NUMBER;jj++) {  //computes the system temperatures for all inputs
			allTsys[jj]=(double)samp.tpi[jj]*m_KCountsRatio[jj];
		}
		for (long i=0;i<m_dataHeader.channels;i++) {
			//sample[i]=samp.tpi[m_dataHeader.id[i]];  // stores the tpi for the enabled sections
			sample[i]=0.0;//samp.tpi[m_dataHeader.id[i]];  // stores the tpi for the enabled sections
			tsys[i]=allTsys[m_dataHeader.id[i]]; // stores the tsys for th enable inputs
			//printf("section %ld, %lf, %lf, %ld\n",i,sample[i],tsys[i],m_dataHeader.id[i]);
		}
		//if (buffer.copy((const char *)&hd,sizeof(Backends::TDumpHeader))==0) printf("COPIA FATTA CON SUCCESSO!!\n");
		//if (buffer.copy((const char *)sample,hd.dumpSize)==0) printf("COPIA FATTA CON SUCCESSO!!\n");
		buffer.copy((const char *)&hd,sizeof(Backends::TDumpHeader));
		buffer.copy((const char *)tsys,sizeof(double)*m_dataHeader.channels);
		buffer.copy((const char *)sample,m_dataHeader.sampleSize*m_dataHeader.channels);
		//memcpy(buffer+sizeof(Backends::TDumpHeader),sample,hd.dumpSize);
		#ifndef BKD_DEBUG
		try {
		     // m_sender->getSender()->sendData(FLOW_NUMBER,(const char *)&buffer,
		     //		  sizeof(Backends::TDumpHeader)+buffer.hd.dumpSize);
			//m_sender->getSender()->sendData(FLOW_NUMBER,(const char *)&hd,sizeof(Backends::TDumpHeader));
			//m_sender->getSender()->sendData(FLOW_NUMBER,(const char *)sample,hd.dumpSize);
			//if (!m_stop) {
			if (m_go) {
                printf("m_go\n");
				m_sender->getSender()->sendData(FLOW_NUMBER,&buffer);
				m_sending=true;
			}
			else {
			}
		      //m_sender->getSender()->sendData(FLOW_NUMBER,(const char *)sample,hd.dumpSize);
		}
		catch (AVSendFrameErrorExImpl& ex) {
			_ADD_BACKTRACE(BackendsErrors::TXErrorExImpl,impl,ex,"CSenderThread::computeSample()");
			impl.setDetails("raw data could not be sent");
			//impl.log();
			_IRA_LOGFILTER_LOG_EXCEPTION(impl,LM_ERROR);
		}
		catch (...) {
			_EXCPT(ComponentErrors::UnexpectedExImpl,impl,"CSenderThread::computeSample()");
			//throw impl.getComponentErrorsEx();
			_IRA_LOGFILTER_LOG_EXCEPTION(impl,LM_ERROR);
		}
		#else
		if (m_go) {
			printf("Time: %d-%d, %02d:%02d:%02d.%d Size: %d Cal: %d\n ",samp.start.year(),samp.start.dayOfYear(),samp.start.hour(),
										samp.start.minute(),samp.start.second(),samp.start.microSecond(),hd.dumpSize,hd.calOn);
			for (int y=0;y<m_dataHeader.channels;y++) {
				printf("%ld %f - ",m_dataHeader.id[y],sample[y]);
			}
			printf("\n");
			m_sending=true;
		}
		#endif
		buffer.reset();
		//finally clear the integration...in order to stat a new one the next step
		clearIntegration(samp);
	}
}
