/***********************************************
HAYESDUINO PROJECT - COPYRIGHT 2013, PAYTON BYRD

Project homepage: http://hayesduino.codeplex.com
License: http://hayesduino.codeplex.com/license
***********************************************/
#include "HardwareSerial.h"

#ifdef UBRR1H
#define __MEGA__
#define POWER_LED 29
#else
#define __UNO__
#endif

#ifndef _MODEMBASE_h
#define _MODEMBASE_h
#include <Stream.h>
#include <SD.h>
#include "EthernetClient.h"

#include "Arduino.h"
#include "DEBUG.h"
#include "Global.h"

#define STATUS_LED		 8

// Flow control buffer size - must be power of 2 for efficient modulo
#define TX_BUFFER_SIZE 256
#define TX_BUFFER_MASK (TX_BUFFER_SIZE - 1)

// Flow control thresholds
#define RX_FLOW_STOP_THRESHOLD 48   // De-assert CTS when RX buffer > this
#define RX_FLOW_START_THRESHOLD 16  // Re-assert CTS when RX buffer < this

#ifdef __UNO__
#define DTE_RTS  2  // Orange
#define DCE_CTS  2
#define DTE_DTR  7  // White/Green
#define DCE_DTR	 7
#define DCE_RI   4  // White/Brown
#define DTE_DCD  5  // Brown
#define DCE_DCD  5
#define DTE_CTS  6  // White/Orange
#define DCE_RTS  6
#define DTE_DSR  3  // White/Blue
#define TxD      0  // Blue
#define RxD      1 // Green
#else
// MEGA
#define DTE_RTS  22  // Orange
#define DCE_CTS  22
#define DTE_DTR  23  // White/Green
#define DCE_DTR  23
#define DCE_RI   24  // White/Brown
#define DTE_DCD  25  // Brown
#define DCE_DCD  25
#define DTE_CTS  27  // White/Orange
#define DCE_RTS  27
#define DTE_DSR  29  // White/Blue
#define TxD      18  // Blue
#define RxD      19 // Green

//#define DTE_RTS  2  // Orange
//#define DCE_CTS  2
//#define DTE_DTR  7  // White/Green
//#define DCE_DTR	 7
//#define DCE_RI   4  // White/Brown
//#define DTE_DCD  5  // Brown
//#define DCE_DCD  5
//#define DTE_CTS  6  // White/Orange
//#define DCE_RTS  6
//#define DTE_DSR  3  // White/Blue
//#define TxD      19  // Blue
//#define RxD      18 // Green
#endif

class ModemBase : public Stream
{
 private:
	int _escapeCount;
	char _lastCommandBuffer[81];
	char _commandBuffer[81];

	HardwareSerial* _serial;

	uint32_t _baudRate;
	
	bool _isCommandMode;
	bool _isConnected;
	bool _isRinging;
	uint8_t _isDcdInverted;
	
	// === Hardware Flow Control ===
	// TX buffer for flow-controlled output to computer
	uint8_t _txBuffer[TX_BUFFER_SIZE];
	volatile uint16_t _txHead;  // Read position (next byte to send)
	volatile uint16_t _txTail;  // Write position (next byte to store)
	
	// Flow control settings
	bool _hwFlowControl;        // true = use RTS/CTS hardware flow control
	bool _ctsToComputerState;   // Current state of CTS we're sending to computer
	
	// Flow control internal methods
	bool canSendToComputer(void);   // Check if computer's RTS allows us to send
	int txBufferSpace(void);         // Available space in TX buffer
	void txEnqueue(uint8_t c);       // Add byte to TX buffer (blocks if full)
	void txDequeue(void);            // Send bytes from buffer if allowed
	void updateCtsOutput(void);      // Update CTS based on our RX buffer state

	bool _echoOn;
	bool _verboseResponses;
	bool _quietMode;

	bool _S0_autoAnswer;			// Default false
	uint8_t _S1_ringCounter;		// Default 0
	uint8_t _S2_escapeCharacter;	// Default 43
	uint8_t _S3_crCharacter;		// Default 13
	uint8_t _S4_lfCharacter;		// Default 10
	uint8_t _S5_bsCharacter;		// Default 8
	uint8_t _S6_waitBlindDial;		// Default 2 seconds
	uint8_t _S7_waitForCarrier;		// Default 50 seconds
	uint8_t _S8_pauseForComma;		// Default 2 seconds
	uint8_t _S9_cdResponseTime;		// Default 6 (0.6 seconds)
	uint8_t _S10_delayHangup;		// Default 14 (1.4 seconds)
	uint8_t _S11_dtmf;				// Default 95 miliseconds
	uint8_t _S12_escGuardTime;		// Default 50 (1.0 second)
	uint8_t _S18_testTimer;			// Default 0 seconds
	uint8_t _S25_delayDTR;			// Default 5
	uint8_t _S26_delayRTS2CTS;		// Default 5 miliseconds
	uint8_t _S30_inactivityTimer;	// Default 0 (disable)
	uint8_t _S37_lineSpeed;			// Default 0 (auto)
	uint8_t _S38_delayForced;		// Default 20 seconds
	/*
S37 Command options:
0 Attempt auto mode connection
1 Attempt to connect at 300 bit/s
2 Attempt to connect at 300 bit/s
3 Attempt to connect at 300 bit/s
5 Attempt to connect at 1200 bit/s
6 Attempt to connect at 2400 bit/s
7 Attempt to connect in V.23 75/1200 mode.
8 Attempt to connect at 9600 bit/s
9 Attempt to connect at 12000 bit/s
10 Attempt to connect at 14400 bit/s
	*/

	void resetCommandBuffer(bool);

	void (*onDisconnect)(EthernetClient *client);
	void (*onDialout)(char*, ModemBase*);

	void setLineSpeed(void);
	void loadDefaults(void);
	void saveDefaults(void);
	void writeAddressBook(uint16_t, char *);
	char* getAddressBook(uint16_t);
#ifndef __UNO__
	bool processCommandBufferExtended(EthernetClient *client);
#endif
	void printOK(void);
	void printResponse(const char* code, const char* msg);
	void printResponse(const char* code, const __FlashStringHelper * msg);
	int getString(EthernetClient *client, char *buffer, int maxLength);

 public:
	 ModemBase();

	void begin(
			HardwareSerial *serial, 
			void (*onDisconnectHandler)(EthernetClient *client),
			void (*onDialoutHandler)(char*, ModemBase*));

  	 virtual int available(void);
     virtual int peek(void);
     virtual int read(void);
     virtual void flush(void);
     virtual size_t write(uint8_t);

	 void factoryReset(void);
	 uint32_t getBaudRate(void);
	 void setDefaultBaud(uint32_t baudRate);
	 void setDcdInverted(char isInverted);
	 bool getDcdInverted(void);
	 bool getIsConnected(void);
	 bool getIsRinging(void);
	 void setIsRinging(bool);
	 bool getIsCommandMode(void);
	 int toggleCarrier(boolean isHigh);
	 void disconnect(EthernetClient *client);
	 void connect(EthernetClient *client);
	 void connectOut(void);

	 void processCommandBuffer(EthernetClient *client);
	 void processData(EthernetClient *client, File *myLogFile);
	 
	 void resetToDefaults(void);
	 
	 // Flow control public interface
	 void serviceTxBuffer(void);     // Call from main loop to drain TX buffer
	 void setHwFlowControl(bool enabled);
	 bool getHwFlowControl(void);
	 void flushTxBuffer(void);       // Force flush with timeout
	 
	 // Bulk write override for efficiency
	 virtual size_t write(const uint8_t *buffer, size_t size);

	 using Print::write;
};

#endif
