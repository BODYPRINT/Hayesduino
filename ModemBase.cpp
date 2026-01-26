/***********************************************
HAYESDUINO PROJECT - COPYRIGHT 2013, PAYTON BYRD

Project homepage: http://hayesduino.codeplex.com
License: http://hayesduino.codeplex.com/license
***********************************************/
#include "ModemBase.h"
#include "Dns.h"
#include "EthernetClient.h"
#include "Ethernet.h"
#include "HardwareSerial.h"

#define DEBUG 0

#if DEBUG == 1
#include "Logger.h"
#endif

#include "EEPROM.h"

#ifdef UBRR1H
#define __MEGA__
#define POWER_LED 29
#else
#define __UNO__
#endif

int ModemBase::getString(EthernetClient *client, char *buffer, int maxLength)
{
	char counter = 0;
	char c;

	while(client->available() && counter++ < maxLength)
	{
		c = client->read();
		_serial->print(c);
		buffer[counter] = c;
		if(c == '\n')
		{
			buffer[counter+1] = '\0';
			break;
		}
	}
	
	return counter;
}

// =============================================================================
// HARDWARE FLOW CONTROL IMPLEMENTATION
// Based on Zimodem's proven approach: buffered output with RTS/CTS checking
// =============================================================================

// Check if the computer's RTS signal allows us to send data
// Signal is INVERTED by RS-232 level shifter: LOW = asserted (ready)
bool ModemBase::canSendToComputer(void) {
	if (!_hwFlowControl) {
		return true;  // Flow control disabled, always allowed
	}
	
	// DCE_CTS (pin 22) is actually RTS FROM the computer (naming is confusing)
	// With inversion: LOW = computer is ready to receive
	return (digitalRead(DCE_CTS) == LOW);
}

// Calculate available space in the TX buffer
int ModemBase::txBufferSpace(void) {
	if (_txTail >= _txHead) {
		return TX_BUFFER_SIZE - (_txTail - _txHead) - 1;
	}
	return _txHead - _txTail - 1;
}

// Add a byte to the TX buffer, blocking if necessary
// This is the core of flow control - it respects backpressure
void ModemBase::txEnqueue(uint8_t c) {
	// Fast path: if buffer is empty and we can send, write directly
	if (_txHead == _txTail && canSendToComputer()) {
		if (_serial->availableForWrite() > 0) {
			_serial->write(c);
			return;
		}
	}
	
	// Slow path: buffer the byte and wait for space
	unsigned long startTime = millis();
	while (txBufferSpace() < 1) {
		txDequeue();  // Try to drain some bytes
		
		// Timeout after 5 seconds to prevent permanent lockup
		if (millis() - startTime > 5000) {
			// Force write - something is very wrong
			_serial->write(c);
			return;
		}
		
		// Brief yield to allow other processing
		delayMicroseconds(100);
	}
	
	// Add to buffer
	_txBuffer[_txTail] = c;
	_txTail = (_txTail + 1) & TX_BUFFER_MASK;
}

// Drain the TX buffer when flow control allows
void ModemBase::txDequeue(void) {
	// Nothing to send?
	if (_txHead == _txTail) return;
	
	// Flow control blocking us?
	if (!canSendToComputer()) return;
	
	// Send as many bytes as the serial port can accept
	while (_txHead != _txTail && canSendToComputer()) {
		if (_serial->availableForWrite() <= 0) break;
		
		_serial->write(_txBuffer[_txHead]);
		_txHead = (_txHead + 1) & TX_BUFFER_MASK;
	}
}

// Update CTS output to the computer based on our receive buffer state
// This tells the computer whether we can accept more data
void ModemBase::updateCtsOutput(void) {
	if (!_hwFlowControl) {
		// Flow control disabled, always allow
		digitalWrite(DCE_RTS, LOW);  // Assert CTS (inverted: LOW = active)
		return;
	}
	
	int rxUsed = _serial->available();  // Bytes waiting in RX buffer
	
	if (rxUsed > RX_FLOW_STOP_THRESHOLD) {
		// Buffer getting full, tell computer to stop
		if (_ctsToComputerState) {
			digitalWrite(DCE_RTS, HIGH);  // De-assert CTS (inverted: HIGH = stop)
			_ctsToComputerState = false;
		}
	} else if (rxUsed < RX_FLOW_START_THRESHOLD) {
		// Buffer has space, allow computer to send
		if (!_ctsToComputerState) {
			digitalWrite(DCE_RTS, LOW);  // Assert CTS (inverted: LOW = active)
			_ctsToComputerState = true;
		}
	}
	// Hysteresis: if between thresholds, maintain current state
}

// Public: call from main loop to service the TX buffer
void ModemBase::serviceTxBuffer(void) {
	txDequeue();
	updateCtsOutput();
}

// Public: enable/disable hardware flow control
void ModemBase::setHwFlowControl(bool enabled) {
	_hwFlowControl = enabled;
	if (!enabled) {
		// Immediately assert CTS when disabling flow control
		digitalWrite(DCE_RTS, LOW);
		_ctsToComputerState = true;
	}
}

bool ModemBase::getHwFlowControl(void) {
	return _hwFlowControl;
}

// Public: force flush the TX buffer with timeout
void ModemBase::flushTxBuffer(void) {
	unsigned long startTime = millis();
	while (_txHead != _txTail) {
		txDequeue();
		if (millis() - startTime > 5000) break;  // Timeout
	}
	_serial->flush();
}

// Bulk write override for efficiency
size_t ModemBase::write(const uint8_t *buffer, size_t size) {
	for (size_t i = 0; i < size; i++) {
		txEnqueue(buffer[i]);
	}
	return size;
}

// =============================================================================


int ModemBase::available(void) { if(_serial) return _serial->available(); 
#if DEBUG == 1
lggr.println(F("No serial!")); 
#endif
return 0; }
int ModemBase::peek(void) { if(_serial) return _serial->peek(); 
#if DEBUG == 1
lggr.println(F("No serial!")); 
#endif
return 0; }
int ModemBase::read(void) { if(_serial) return _serial->read(); 
#if DEBUG == 1
lggr.println(F("No serial!")); 
#endif
return 0; }
void ModemBase::flush(void) { if(_serial) _serial->flush(); 
#if DEBUG == 1
lggr.println(F("No serial!"));
#endif
}
size_t ModemBase::write(uint8_t var) { 
	if(_serial) {
		txEnqueue(var);  // Use flow-controlled buffer instead of direct write
		return 1;
	}
#if DEBUG == 1
	lggr.println(F("No serial!")); 
#endif
	return 0; 
}

void ModemBase::resetCommandBuffer(bool forceReset)
{
	memset(_commandBuffer, 0, strlen(_commandBuffer));
}

ModemBase::ModemBase()
{
	// Initialize flow control state FIRST (before any I/O)
	_txHead = 0;
	_txTail = 0;
	_hwFlowControl = true;  // Enable by default - safer for high speeds
	_ctsToComputerState = true;
	
	// Pin directions for Arduino as DCE (modem)
	// Note: Signal names in code are confusing - see FLOWCONTROL_FIX.md
	
	// OUTPUTS to computer:
	pinMode(DCE_RI , OUTPUT);   // Pin 24 - Ring Indicator to computer
	pinMode(DCE_RTS, OUTPUT);   // Pin 27 - Actually CTS to computer (misnamed)
	pinMode(DCE_DCD, OUTPUT);   // Pin 25 - DCD to computer (FIXED: was INPUT)
	pinMode(DTE_DSR, OUTPUT);   // Pin 29 - DSR to computer (not connected)
	
	// INPUTS from computer:
	pinMode(DCE_CTS, INPUT_PULLUP);  // Pin 22 - Actually RTS from computer (misnamed)
	pinMode(DCE_DTR, INPUT_PULLUP);  // Pin 23 - DTR from computer (FIXED: was OUTPUT)

	// Initialize outputs
	// Note: Signals are INVERTED by level shifter, so LOW = asserted
	digitalWrite(DCE_RI, HIGH);      // RI not asserted (inverted: HIGH = inactive)
	digitalWrite(DCE_RTS, LOW);      // CTS asserted - computer can send (inverted: LOW = active)
	digitalWrite(DTE_DSR, LOW);      // DSR asserted (inverted: LOW = active)
	digitalWrite(DCE_DCD, toggleCarrier(false));  // DCD based on carrier state
}

void ModemBase::factoryReset(void)
{
	EEPROM.write(E_MODE_ADDRESS, (uint8_t)true);
	EEPROM.write(V_MODE_ADDRESS, (uint8_t)true);
	EEPROM.write(Q_MODE_ADDRESS, (uint8_t)false);

	EEPROM.write(S1_ADDRESS, 0);
	EEPROM.write(S2_ADDRESS, 43);
	EEPROM.write(S3_ADDRESS, 13);
	EEPROM.write(S4_ADDRESS, 10);
	EEPROM.write(S5_ADDRESS, 8);
	EEPROM.write(S6_ADDRESS, 2);
	EEPROM.write(S7_ADDRESS, 50);
	EEPROM.write(S8_ADDRESS, 2);
	EEPROM.write(S9_ADDRESS, 6);
	EEPROM.write(S10_ADDRESS, 14);
	EEPROM.write(S11_ADDRESS, 95);
	EEPROM.write(S12_ADDRESS, 50);
	EEPROM.write(S18_ADDRESS, 0);
	EEPROM.write(S25_ADDRESS, 5);
	EEPROM.write(S26_ADDRESS, 5);
	EEPROM.write(S30_ADDRESS, 0);
	EEPROM.write(S37_ADDRESS, 6);
	EEPROM.write(S38_ADDRESS, 20);
	EEPROM.write(S90_ADDRESS, 0);

	EEPROM.write(MODEM_INITIALIZED_ADDRESS, MODEM_INITIALIZED_STATE);

	writeAddressBook(ADDRESS_BOOK_START + (ADDRESS_BOOK_LENGTH * 0), 
		(char*)F("commodoreserver.com:1541"));

	//if(Serial) Serial.println(F("Initialized modem to factory defaults."));
	if(Serial) println(F("INITIALIZED MODEM SETTINGS TO FACTORY DEFAULTS."));
}

void ModemBase::saveDefaults(void)
{
	EEPROM.write(E_MODE_ADDRESS, (uint8_t)_echoOn);
	EEPROM.write(V_MODE_ADDRESS, (uint8_t)_verboseResponses);
	EEPROM.write(Q_MODE_ADDRESS, (uint8_t)_quietMode);

	EEPROM.write(S1_ADDRESS, _S1_ringCounter);
	EEPROM.write(S2_ADDRESS, _S2_escapeCharacter);
	EEPROM.write(S3_ADDRESS, _S3_crCharacter);
	EEPROM.write(S4_ADDRESS, _S4_lfCharacter);
	EEPROM.write(S5_ADDRESS, _S5_bsCharacter);
	EEPROM.write(S6_ADDRESS, _S6_waitBlindDial);
	EEPROM.write(S7_ADDRESS, _S7_waitForCarrier);
	EEPROM.write(S8_ADDRESS, _S8_pauseForComma);
	EEPROM.write(S9_ADDRESS, _S9_cdResponseTime);
	EEPROM.write(S10_ADDRESS, _S10_delayHangup);
	EEPROM.write(S11_ADDRESS, _S11_dtmf);
	EEPROM.write(S12_ADDRESS, _S12_escGuardTime);
	EEPROM.write(S18_ADDRESS, _S18_testTimer);
	EEPROM.write(S25_ADDRESS, _S25_delayDTR);
	EEPROM.write(S26_ADDRESS, _S26_delayRTS2CTS);
	EEPROM.write(S30_ADDRESS, _S30_inactivityTimer);
	EEPROM.write(S37_ADDRESS, _S37_lineSpeed);
	EEPROM.write(S38_ADDRESS, _S38_delayForced);
	EEPROM.write(S90_ADDRESS, (uint8_t)_isDcdInverted);

	EEPROM.write(MODEM_INITIALIZED_ADDRESS, MODEM_INITIALIZED_STATE);
}

void ModemBase::loadDefaults(void)
{
	if(EEPROM.read(MODEM_INITIALIZED_ADDRESS) == MODEM_INITIALIZED_STATE) //Do we have values saved?
	{
		_echoOn = (bool)EEPROM.read(E_MODE_ADDRESS);                        //Yes, Load Value
		_verboseResponses = (bool)EEPROM.read(V_MODE_ADDRESS);
		_quietMode = (bool)EEPROM.read(Q_MODE_ADDRESS);

		_S0_autoAnswer = false;
		_S1_ringCounter = EEPROM.read(S1_ADDRESS);
		_S2_escapeCharacter = EEPROM.read(S2_ADDRESS);
		_S3_crCharacter = EEPROM.read(S3_ADDRESS);
		_S4_lfCharacter = EEPROM.read(S4_ADDRESS);
		_S5_bsCharacter = EEPROM.read(S5_ADDRESS);
		_S6_waitBlindDial = EEPROM.read(S6_ADDRESS);
		_S7_waitForCarrier = EEPROM.read(S7_ADDRESS);
		_S8_pauseForComma = EEPROM.read(S8_ADDRESS);
		_S9_cdResponseTime = EEPROM.read(S9_ADDRESS);
		_S10_delayHangup = EEPROM.read(S10_ADDRESS);
		_S11_dtmf = EEPROM.read(S11_ADDRESS);
		_S12_escGuardTime = EEPROM.read(S12_ADDRESS);
		_S18_testTimer = EEPROM.read(S18_ADDRESS);
		_S25_delayDTR = EEPROM.read(S25_ADDRESS);
		_S26_delayRTS2CTS = EEPROM.read(S26_ADDRESS);
		_S30_inactivityTimer = EEPROM.read(S30_ADDRESS);
		_S37_lineSpeed = EEPROM.read(S37_ADDRESS);
		_S38_delayForced = EEPROM.read(S38_ADDRESS);

		_isDcdInverted = EEPROM.read(S90_ADDRESS);
	}
	else
	{
		resetToDefaults();                                              //No, Setup factory defaults
	}
}

void ModemBase::begin(                                  //Begin ModemBase Function
	HardwareSerial *serial,                               
	void (*onDisconnectHandler)(EthernetClient *client),
	void (*onDialoutHandler)(char*, ModemBase*))
{
#if DEBUG == 1
	lggr.println(F("Beginning ModemBase..."));
#endif

	onDisconnect = onDisconnectHandler;
	onDialout = onDialoutHandler;

	_escapeCount = 0;

	if(serial)
	{
		_serial = serial;
	}
	else
	{
#if DEBUG == 1
		lggr.println(F("serial is not initialized. panicking."));
#endif
		while(true);
	}

	_isCommandMode = true;
	_isConnected = false;
	_isRinging = false;

	loadDefaults();                                       //Load Modem Values 

	setLineSpeed();                                       //Set Line Speed

	digitalWrite(DCE_DCD, toggleCarrier(false));
	digitalWrite(DCE_RTS, HIGH);
	digitalWrite(DCE_RI, LOW);

	resetCommandBuffer(true);

#ifdef __UNO__
	println(F("COMET BBS READY."));
	//print(F("S90=")); println((int)_isDcdInverted);
#else
	println(F("HAYESDUINO EXTENDED SET READY."));
	print(F("Flow Control: "));
	println(_hwFlowControl ? F("RTS/CTS (AT&K3)") : F("OFF (AT&K0)"));
#endif

#if DEBUG == 1
		lggr.println(F("Modem initialized."));
#endif
}

uint32_t ModemBase::getBaudRate(void)
{
	return _baudRate;
}

void ModemBase::setDefaultBaud(uint32_t baudRate)
{
	_baudRate = baudRate;
	_serial->begin(baudRate);
#if DEBUG == 1
	lggr.print(F("SET DEFAULT BAUD RATE: ")); lggr.println(baudRate);
#endif
}

void ModemBase::setDcdInverted(char isInverted)
{
	_isDcdInverted = isInverted;
}

bool ModemBase::getDcdInverted(void)
{
	return _isDcdInverted == 1;
}

bool ModemBase::getIsConnected(void)
{
	return _isConnected;
}

bool ModemBase::getIsRinging(void)
{
	return _isRinging;
}

void ModemBase::setIsRinging(bool value)
{
	_isRinging = value;
}

bool ModemBase::getIsCommandMode(void)
{
	return _isCommandMode;
}

int ModemBase::toggleCarrier(boolean isHigh)
{

	int result = 0; //_isDcdInverted ? (isHigh ? LOW : HIGH) : (isHigh ? HIGH : LOW);
	switch(_isDcdInverted)
	{
	case 0: result = (int)(!isHigh); break;
	case 1: result = (int)(isHigh); break;
	case 2: result = LOW;
	}
	//digitalWrite(STATUS_LED, result);
	return result;
}

void ModemBase::disconnect(EthernetClient *client)
{
	//println(F("Disconnecting..."));

	_isCommandMode = true;
	_isConnected = false;

	// TODO - According to http://totse2.net/totse/en/technology/telecommunications/trm.html
	//		  The BBS should detect <CR><LF>NO CARRIER<CR><LF> as a dropped carrier sequences.
	//		  DMBBS does not honor this and so I haven't sucessfully tested it, thus it's commented out.

	//delay(100);
	//print('\r'); 
	//print((char)_S4_lfCharacter);
	//print(F("NO CARRIER"));
	//print('\r'); 
	//print((char)_S4_lfCharacter);

	digitalWrite(DCE_RTS, LOW);

	delay(1000);

	if(onDisconnect != NULL)
	{
		onDisconnect(client);
	}

	digitalWrite(DCE_DCD, toggleCarrier(false));

	//delay(5000);
}

void ModemBase::writeAddressBook(uint16_t address, char * host)
{
	for(int i=0; i < 90; ++i)
	{
		EEPROM.write(address + i, host[i]);
	}
}

char * ModemBase::getAddressBook(uint16_t address)                    //Should work for the spoof address book as well
{
  static char result[91];
  for(int i=0; i < 90; ++i)
  {
    result[i] = EEPROM.read(address + i);
  }

  return result;
}

#ifndef __UNO__
bool ModemBase::processCommandBufferExtended(EthernetClient *client)  //Process Extended Commands Extra Feedback
{                                                                     //Prints the value of e.q. ATS100? prints the address at 100
	bool result = false, showOK = false;
	char msg[41];                                                       //Command line size
                                                                      //strcmp returns 0 if it's equal. ? is a wildcard and can be any character
	if(strcmp(_commandBuffer, "ATS0?") == 0)                            //ATS0x  = Auto Answer (x=0 immediate, x>0 use ATS1x value) (Not implemented yet)
	{                                                                    
		sprintf(msg, "%u", _S0_autoAnswer);                               //sprintf is format print where %u = unsigned integer pointer to character 
		_serial->println(msg);
		result = true;
	}
	else if(strcmp(_commandBuffer, ("ATS999?")) == 0)                   //Useless command, why? Prints HAYESDUINO EXTENDED SET to computer
	{
		_serial->println(F("HAYESDUINO EXTENDED SET"));
	}
	else
	if(strcmp(_commandBuffer, "ATS1?") == 0)                            //ATS1x where x = Number of rings for Auto Answer (See above)
	{
		sprintf(msg, "%u", _S1_ringCounter);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS2?") == 0)                            
	{
		sprintf(msg, "%u", _S2_escapeCharacter);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS3?") == 0)
	{
		sprintf(msg, "%u", _S3_crCharacter);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS4?") == 0)
	{
		sprintf(msg, "%u", _S4_lfCharacter);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS5?") == 0)
	{
		sprintf(msg, "%u", _S5_bsCharacter);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS6?") == 0)
	{
		sprintf(msg, "%u", _S6_waitBlindDial);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS7?") == 0)
	{
		sprintf(msg, "%u", _S7_waitForCarrier);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS8?") == 0)
	{
		sprintf(msg, "%u", _S8_pauseForComma);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS9?") == 0)
	{
		sprintf(msg, "%u", _S9_cdResponseTime);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS10?") == 0)
	{
		sprintf(msg, "%u", _S10_delayHangup);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS11?") == 0)
	{
		sprintf(msg, "%u", _S11_dtmf);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS12?") == 0)
	{
		sprintf(msg, "%u", _S12_escGuardTime);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS18?") == 0)
	{
		sprintf(msg, "%u", _S18_testTimer);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS25?") == 0)
	{
		sprintf(msg, "%u", _S25_delayDTR);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS26?") == 0)
	{
		sprintf(msg, "%u", _S26_delayRTS2CTS);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS30?") == 0)
	{
		sprintf(msg, "%u", _S30_inactivityTimer);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS37?") == 0)
	{
		sprintf(msg, "%u", _S37_lineSpeed);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS38?") == 0)
	{
		sprintf(msg, "%u", _S38_delayForced);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS90?") == 0)
	{
		sprintf(msg, "%u", _isDcdInverted);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATE?") == 0)
	{
		sprintf(msg, "%u", _echoOn);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATV?") == 0)
	{
		sprintf(msg, "%u", _verboseResponses);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATQ?") == 0)
	{
		sprintf(msg, "%u", _quietMode);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS300?") == 0)
	{
		char byte = EEPROM.read(0);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS301?") == 0)
	{
		char byte = EEPROM.read(1);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS302?") == 0)
	{
		char byte = EEPROM.read(2);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS303?") == 0)
	{
		char byte = EEPROM.read(3);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS304?") == 0)
	{
		char byte = EEPROM.read(4);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS305?") == 0)
	{
		char byte = EEPROM.read(5);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS306?") == 0)
	{
		char byte = EEPROM.read(6);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS307?") == 0)
	{
		char byte = EEPROM.read(7);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS308?") == 0)
	{
		char byte = EEPROM.read(8);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS309?") == 0)
	{
		char byte = EEPROM.read(9);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS310?") == 0)
	{
		char byte = EEPROM.read(10);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS311?") == 0)
	{
		char byte = EEPROM.read(11);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS312?") == 0)
	{
		char byte = EEPROM.read(12);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS313?") == 0)
	{
		char byte = EEPROM.read(13);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS314?") == 0)
	{
		char byte = EEPROM.read(14);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS315?") == 0)
	{
		char byte = EEPROM.read(15);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS316?") == 0)
	{
		char byte = EEPROM.read(16);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS317?") == 0)
	{
		char byte = EEPROM.read(17);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS318?") == 0)
	{
		char byte = EEPROM.read(18);
		sprintf(msg, "%u", byte);
		_serial->println(msg);
		result = true;
	}
	else
  if(strcmp(_commandBuffer, "ATS100?") == 0)
  {
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_0));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_0));
    _serial->println(msg);
    result = true;
  }
  else
  if(strcmp(_commandBuffer, "ATS101?") == 0)
  {
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_1));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_1));
    _serial->println(msg);
    result = true;
  }
  else
	if(strcmp(_commandBuffer, "ATS102?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_2));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_2));
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS103?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_3));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_3));
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS104?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_4));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_4));
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS105?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_5));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_5));
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS106?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_6));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_6));
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS107?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_7));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_7));
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS108?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_8));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_8));
		_serial->println(msg);
		result = true;
	}
	else
	if(strcmp(_commandBuffer, "ATS109?") == 0)
	{
    sprintf(msg, "Address: %s    ", getAddressBook(ADDRESS_BOOK_9));
    _serial->print(msg);
    sprintf(msg, "Phone: %s    ", getAddressBook(SPOOF_9));
		_serial->println(msg);
		result = true;
	}

	if(showOK)
	{
		delay(500);
		printOK();
	}

	return result;
}
#endif


void ModemBase::processCommandBuffer(EthernetClient *client)
{
	for(int i=0; i < strlen(_commandBuffer); ++i)           //Make the command buffer all upper case
	{
		_commandBuffer[i] = toupper(_commandBuffer[i]);       //To Upper
	}

	if(strcmp(_commandBuffer, ("AT/")) == 0)                //Repeat last command
	{
		strcpy(_commandBuffer, _lastCommandBuffer);
	}

	if(strcmp(_commandBuffer, ("ATZ")) == 0)                //Reset settings to startup values
	{
		loadDefaults();
		printOK();
	}
	else if(strncmp(_commandBuffer, ("ATT "), 4) == 0)      //Get DATETIME from server
	{
		
		EthernetClient *newClient = new EthernetClient();

		IPAddress remote_addr;
		String result;
		int counter = 0;
		char buffer[81];
		char host[81];
		strncpy(host, _commandBuffer + 5, 80);
		host[strlen(host) - 1] = '\0';

		DNSClient dns;

		dns.begin(Ethernet.dnsServerIP());
		dns.getHostByName(_commandBuffer + 4, remote_addr);
		//remote_addr.printTo(*_serial);
		if(newClient->connect(remote_addr, 13))
		{
			delay(100);
			if(newClient->available())
			{
				while(counter++ < 5)
				{
					getString(newClient, buffer, 80);
					if(strlen(buffer) > 0) break;
				}

				if(counter < 5)
				{
					_serial->println(result);
				}
				else
				{
					_serial->println(F("INVALID RESPONSE."));
				}
			}
			else
			{
				_serial->println(F("no data"));
			}

			newClient->stop();
			delete newClient;
		}
		else
		{
			_serial->println(F("COULD NOT CONNECT."));
		}
	}
	else if(strcmp(_commandBuffer, ("AT&W")) == 0)          //Write settings to EEPROM
	{
		saveDefaults();
#if DEBUG == 1
		lggr.println("Saved to defaults.");
#endif
		printOK();
	}
	else if(strcmp(_commandBuffer, ("AT&F")) == 0)          //Factory Reset
	{
		if(strcmp(_lastCommandBuffer, ("AT&F")) == 0)
		{
			resetToDefaults();
			loadDefaults();
			printOK();
		}
		else
		{
			_serial->println(F("send command again to verify."));
		}
	}
	else if(strcmp(_commandBuffer, ("ATA")) == 0)           //Answer Call
	{
		_isConnected = true;
		_isCommandMode = false;
		_isRinging = false;

		if(_baudRate == 38400)
		{
			printResponse("28", F("CONNECT 38400"));
		}
		else if(_baudRate == 19200)
		{
			printResponse("14", F("CONNECT 19200"));
		}
		else if(_baudRate == 14400)
		{
			printResponse("13", F("CONNECT 14400"));
		}
		else if(_baudRate == 9600)
		{
			printResponse("12", F("CONNECT 9600"));
		}
		else if(_baudRate == 4800)
		{
			printResponse("11", F("CONNECT 4800"));
		}
		else if(_baudRate == 2400)
		{
			printResponse("10", F("CONNECT 2400"));
		}
		else if(_baudRate == 1200)
		{
			printResponse("5", F("CONNECT 1200"));
		}
		else
		{
			if(!_verboseResponses)    
				_serial->println('1');
			else
			{
				_serial->print(F("CONNECT "));
				_serial->println(_baudRate);
			}
		}

		digitalWrite(DCE_RTS, LOW);
	}
	else if(strcmp(_commandBuffer, ("ATD")) == 0)           //Dial Outs
	{
		////_isConnected = true;
	}
  else if(strncmp(_commandBuffer, ("ATDT "), 5) == 0 ||         //Check for valid dial out commands.
          strncmp(_commandBuffer, ("ATDP "), 5) == 0 ||
          strncmp(_commandBuffer, ("ATD "), 4) == 0)            
  {
    if(onDialout != NULL)
    {
      onDialout(strstr(_commandBuffer, " ") + 1, this);         //This is the dialout number or address
    }
    else
    {
      println(F("onDialout is null"));
    }
  }
  else if(strncmp(_commandBuffer, ("ATDT"), 4) == 0)            
  {
    if(onDialout != NULL)
    {
      onDialout(strstr(_commandBuffer, "ATDT") + 4, this);
    }
    else
    {
      println(F("onDialout is null"));
    }
  }
	else if(strncmp(_commandBuffer, ("ATD"), 3) == 0)
	{
		if(onDialout != NULL)
		{
			switch(_commandBuffer[3])
			{
			case '0': onDialout(getAddressBook(ADDRESS_BOOK_0), this); break;
			case '1': onDialout(getAddressBook(ADDRESS_BOOK_1), this); break;
			case '2': onDialout(getAddressBook(ADDRESS_BOOK_2), this); break;
			case '3': onDialout(getAddressBook(ADDRESS_BOOK_3), this); break;
			case '4': onDialout(getAddressBook(ADDRESS_BOOK_4), this); break;
			case '5': onDialout(getAddressBook(ADDRESS_BOOK_5), this); break;
			case '6': onDialout(getAddressBook(ADDRESS_BOOK_6), this); break;
			case '7': onDialout(getAddressBook(ADDRESS_BOOK_7), this); break;
			case '8': onDialout(getAddressBook(ADDRESS_BOOK_8), this); break;
			case '9': onDialout(getAddressBook(ADDRESS_BOOK_9), this); break;
			}
		}
	}
	else if((strcmp(_commandBuffer, ("ATH0")) == 0          //Hang up
		|| strcmp(_commandBuffer, ("ATH")) == 0))
	{
#if DEBUG == 1
		lggr.println(F("Hanging up...."));
#endif
		disconnect(client);
	}
	else if(strcmp(_commandBuffer, ("ATO")) == 0 &&         //Return to Data Mode
		_isConnected)
	{
		_isCommandMode = false;
	}
	else if(strncmp(_commandBuffer, ("AT"), 2) == 0)        //More AT Commands
	{
		if(strstr(_commandBuffer, ("E0")) != NULL)            //Echo on & off
		{
			_echoOn = false;
#if DEBUG == 1
			lggr.println("E0");
#endif
		}

		if(strstr(_commandBuffer, ("E1")) != NULL)
		{
			_echoOn = true;
#if DEBUG == 1
			lggr.println("E1");
#endif
		}

		if(strstr(_commandBuffer, ("M0")) != NULL)
		{
#if DEBUG == 1
			lggr.println("M0 - UNUSED");
#endif
		}


		if(strstr(_commandBuffer, ("Q0")) != NULL)          //Quiet Mode on and off
		{
			_verboseResponses = false;
			_quietMode = false;
#if DEBUG == 1
			lggr.println("Q0");
#endif
		}

		if(strstr(_commandBuffer, ("Q1")) != NULL)
		{
			_quietMode = true;
#if DEBUG == 1
			lggr.println("Q1");
#endif
		}

		if(strstr(_commandBuffer, ("V0")) != NULL)            //Verbose mode On and off (Returns the entered value after typing commands)
		{
			_verboseResponses = false;
#if DEBUG == 1
			lggr.println("V0");
#endif
		}

		if(strstr(_commandBuffer, ("V1")) != NULL)
		{
			_verboseResponses = true;
#if DEBUG == 1
			lggr.println("V1");
#endif
		}

		if(strstr(_commandBuffer, ("X0")) != NULL)
		{
#if DEBUG == 1
			lggr.println("X0 - UNUSED");
#endif
		}

		if(strstr(_commandBuffer, ("X1")) != NULL)
		{
#if DEBUG == 1
			lggr.println("X1 - UNUSED");
#endif
		}

		if(strstr(_commandBuffer, ("X2")) != NULL)
		{
#if DEBUG == 1
			lggr.println("X2 - UNUSED");
#endif
		}

		// === Flow Control Commands ===
		// AT&K0 - Disable flow control
		// AT&K3 - Enable RTS/CTS hardware flow control (default)
		// AT&K? - Query flow control status
		if(strstr(_commandBuffer, ("&K0")) != NULL)
		{
			setHwFlowControl(false);
			_serial->println(F("FLOW CONTROL OFF"));
#if DEBUG == 1
			lggr.println("&K0 - Flow control disabled");
#endif
		}

		if(strstr(_commandBuffer, ("&K3")) != NULL)
		{
			setHwFlowControl(true);
			_serial->println(F("FLOW CONTROL RTS/CTS"));
#if DEBUG == 1
			lggr.println("&K3 - RTS/CTS flow control enabled");
#endif
		}

		if(strcmp(_commandBuffer, ("AT&K?")) == 0)
		{
			_serial->print(F("&K="));
			_serial->println(_hwFlowControl ? F("3 (RTS/CTS)") : F("0 (OFF)"));
		}

		char *currentS;
		char temp[100];

		int offset = 0;
		if((currentS = strstr(_commandBuffer, ("S0="))) != NULL)      // === ATS Commands ===
		{
			offset = 3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S0_autoAnswer = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S0=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S1="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S1_ringCounter = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S1=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S2="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S2_escapeCharacter = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S2=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S3="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S3_crCharacter = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S3=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S4="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S4_lfCharacter = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S4=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S5="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S5_bsCharacter = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S5=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S6="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S6_waitBlindDial = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S6=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S7="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S7_waitForCarrier = atoi(temp);
#if DEBUG == 1
			lggr.print(("S7=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S8="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S8_pauseForComma = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S8=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S9="))) != NULL)
		{
			offset =3;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 3, offset - 3);
			_S9_cdResponseTime = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S9=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S10="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S10_delayHangup = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S10=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S11="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S11_dtmf = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S11=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S12="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S12_escGuardTime = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S12=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S18="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S18_testTimer = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S18=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S25="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S25_delayDTR = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S25=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S26="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S26_delayRTS2CTS = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S26=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S30="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S30_inactivityTimer = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S30=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S37="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S37_lineSpeed = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S37=")); lggr.println(temp);
#endif

			EEPROM.write(S37_ADDRESS, _S37_lineSpeed);

			setLineSpeed();

#if DEBUG == 1
			lggr.print(F("Set Baud Rate: ")); lggr.println(_baudRate);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S38="))) != NULL)
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_S38_delayForced = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S38=")); lggr.println(temp);
#endif
		}

		if((currentS = strstr(_commandBuffer, ("S90="))) != NULL)     //Start of non standard ATS commands
		{
			offset =4;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 4, offset - 4);
			_isDcdInverted = atoi(temp);
#if DEBUG == 1
			lggr.print(F("S90=")); lggr.println(temp);
#endif
			print(F("SAVED S90=")); println(temp);
			EEPROM.write(S90_ADDRESS, atoi(temp));
		}

		if((currentS = strstr(_commandBuffer, ("S200="))) != NULL)
		{
			offset =5;
			while(currentS[offset] != '\0'
				&& isDigit(currentS[offset]))
			{
				offset++;
			}

			memset(temp, 0, 100);
			strncpy(temp, currentS + 5, offset - 5);
			_baudRate = atol(temp);
			setDefaultBaud(_baudRate);
#if DEBUG == 1
			lggr.print(F("S200=")); lggr.println(temp);
#endif
//			print(F("SAVED S200=")); println(temp);
//			EEPROM.write(S90_ADDRESS, atoi(temp));
		}

		for(int i=MAC_1 + 300; i<=USE_DHCP + 300; ++i)
		{
			char reg[6];
			sprintf(reg, "S%u=", i);

			if((currentS = strstr(_commandBuffer, reg)) != NULL)
			{
				int value = atoi(currentS + 5);
				EEPROM.write(i - 300, value);
				print(F("SAVED S")); print(i); print("="); println(value);
			}
		}

    for(int i=0; i<10; ++i)                                 //Set Address and save - Note i started at 1 but addresses start at 0 !?
    {                                                       //Fixed :)
      char reg[6];
      sprintf(reg, ("S10%u="), i);
      if((currentS = strstr(_commandBuffer, reg)) != NULL)
      {
        int offset = 5;
        while(currentS[offset] != '\0')
        {
          offset++;
        }

        memset(temp, 0, 100);
        strncpy(temp, currentS + 5, offset - 5);
#if DEBUG == 1
        lggr.print(reg); lggr.println(temp);
#endif
        print(F("SAVED ")); print(reg); print('='); println(temp);
        writeAddressBook(ADDRESS_BOOK_START + (ADDRESS_BOOK_LENGTH * i), temp);
      }
    }
    
    for(int i=0; i<10; ++i)                                 //Set Spoof Number and save
    {                                                       
      char reg[6];
      sprintf(reg, ("S11%u="), i);
      if((currentS = strstr(_commandBuffer, reg)) != NULL)
      {
        int offset = 5;
        while(currentS[offset] != '\0')
        {
          offset++;
        }

        memset(temp, 0, 100);
        strncpy(temp, currentS + 5, offset - 5);
#if DEBUG == 1
        lggr.print(reg); lggr.println(temp);
#endif
        print(F("SAVED ")); print(reg); print('='); println(temp);
        writeAddressBook(SPOOF_START + (SPOOF_LENGTH * i), temp);
      }
    }
#ifndef __UNO__
		if(!processCommandBufferExtended(client))
		{
#endif
			printOK();
#ifndef __UNO__
		}
#endif
	}                                           //============  END OF 'AT' COMMANDS =================
	else
	{
		printResponse("4", F("ERROR"));

		//lggr.println(F("Sent ERROR/4"));
	}

	strcpy(_lastCommandBuffer, _commandBuffer);
	resetCommandBuffer(false);

	//println(F("after resetCommandBuffer(false)")); delay(1000);
}

void ModemBase::connect(EthernetClient *client)
{
	_isConnected = _isRinging = true;

	if(_S0_autoAnswer != 0) 
	{
		strcpy(_commandBuffer, (const char*)F("ATA\n"));
		processCommandBuffer(client);
	}
	else
	{
		printResponse("2", F("RING"));

		digitalWrite(DTE_DCD, toggleCarrier(true));

		digitalWrite(DCE_RI, HIGH);
		delay(250);
		digitalWrite(DCE_RI, LOW);
	}
}

void ModemBase::connectOut()
{
	if(_verboseResponses)
	{
		_serial->print(F("CONNECT "));
	}

	if(_baudRate == 38400)
	{
		printResponse("28", F("38400"));
	}
	else if(_baudRate == 19200)
	{
		printResponse("15", F("19200"));
	}
	else if(_baudRate == 14400)
	{
		printResponse("13", F("14400"));
	}
	else if(_baudRate == 9600)
	{
		printResponse("12", F("9600"));
	}
	else if(_baudRate == 4800)
	{
		printResponse("11", F("4800"));
	}
	else if(_baudRate == 2400)
	{
		printResponse("10", F("2400"));
	}
	else if(_baudRate == 1200)
	{
		printResponse("5", F("1200"));
	}
	else
	{
		if(!_verboseResponses)    
			_serial->println('1');
		else
		{
			_serial->println(_baudRate);
		}
	}


	digitalWrite(DCE_DCD, toggleCarrier(true));

	_isConnected = true;
	_isCommandMode = false;
	_isRinging = false;
}

void ModemBase::processData(EthernetClient *cl, File *myLogFile)
{
	digitalWrite(DCE_RTS, LOW);
	//if(digitalRead(DCE_CTS) == HIGH) Serial.write("::DCE_CTS is high::");
	//if(digitalRead(DCE_CTS) == LOW) Serial.write("::DCE_CTS is low::");
	while(_serial->available())
	{
		// Serial.write("::available::"); // DISABLED - kills throughput
		//digitalWrite(DCE_RTS, HIGH);
		if(_isCommandMode)
		{
			char inbound = toupper(_serial->read());
			// Serial.write(inbound); // DISABLED - debug output
			if(_echoOn && inbound != _S2_escapeCharacter)
			{
				_serial->write(inbound);
			}
			if(inbound == _S2_escapeCharacter) _escapeCount++;
			else _escapeCount = 0;
			if(_escapeCount == 3)
			{
				_escapeCount = 0;

				printOK();
			}
			if(inbound == _S5_bsCharacter)
			{
				if(strlen(_commandBuffer) > 0)
				{
					_commandBuffer[strlen(_commandBuffer) - 1] = '\0';
				}
			}
			else if(inbound != '\r' && inbound != '\n' && inbound != _S2_escapeCharacter)
			{
				_commandBuffer[strlen(_commandBuffer)] = inbound;
			}
			else if(_commandBuffer[0] == 'A' && _commandBuffer[1] == 'T')
			{
#if DEBUG == 1
				lggr.print(F("Processing command "));
				lggr.println(_commandBuffer);
#endif
				processCommandBuffer(cl);
			}
			else
			{
				memset(_commandBuffer, 0, sizeof(_commandBuffer));
			}
		}
		else
		{
			if(_isConnected)
			{
				char inbound = _serial->read();
				if(_echoOn) _serial->write(inbound);
				if(inbound == _S2_escapeCharacter) _escapeCount++;
				else _escapeCount = 0;
				if(_escapeCount == 3)
				{
					_escapeCount = 0;
					_isCommandMode = true;

					if(!_verboseResponses)    
						_serial->println(F("0"));
					else
						_serial->println(F("OK"));
				}

				if(!_isCommandMode)
				{
					int result = cl->write(inbound);
					// myLogFile->write(inbound); // DISABLED: SD writes are slow
					if(result != 1) 
					{
						println();
						print("write error: ");
						println(cl->getWriteError());
					}
				}
			}
		}
	}
	//digitalWrite(DCE_RTS, LOW);
}

void ModemBase::setLineSpeed(void)
{
	switch(_S37_lineSpeed)
	{
	case 0: setDefaultBaud(300); break;
	case 1: setDefaultBaud(300); break;
	case 2: setDefaultBaud(300); break;
	case 3: setDefaultBaud(300); break;
	case 5: setDefaultBaud(1200); break;
	case 6: setDefaultBaud(2400); break;
	case 8: setDefaultBaud(9600); break;
	case 10: setDefaultBaud(14400); break;
	case 11: setDefaultBaud(28800); break;
	case 12: setDefaultBaud(57600); break;
	case 13: setDefaultBaud(115200); break;
	default: setDefaultBaud(2400); break;
	}
}

void ModemBase::resetToDefaults(void)
{
	factoryReset();
}

void ModemBase::printOK(void)
{
	printResponse("0", F("OK"));
}

void ModemBase::printResponse(const char* code, const char* msg)
{
	if(!_verboseResponses)
		_serial->println(code);
	else
		_serial->println(msg);
}

void ModemBase::printResponse(const char* code, const __FlashStringHelper * msg)
{
	if(!_verboseResponses)
		_serial->println(code);
	else
		_serial->println(msg);
}
