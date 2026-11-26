/***********************************************
HAYESDUINO PROJECT - COPYRIGHT 2013, PAYTON BYRD

Project homepage: http://hayesduino.codeplex.com
License: http://hayesduino.codeplex.com/license
***********************************************/

// Copy the supplied modified W5100 library files for Hayesduino before compiling
//Replace w5100.h & w5100.cpp in...
//   Documents\Arduino\libraries\Ethernet\src\utility
//before compiling

#include "Arduino.h"
#include "Display.h"

#ifdef UBRR1H
#define __MEGA__
#define POWER_LED 29
#define DEBUG 1
#else
#define __UNO__
#endif

#include "DEBUG.h"

#include "ModemBase.h"
#include "Ethernet.h"
#include "EthernetClient.h"
#include "EthernetServer.h"
#include "Dns.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "SPI.h"
#include "Global.h"
#include "EEPROM.h"
#include "HardwareSerial.h"

// SD Card Logging — disabled: incomplete/non-functional.
// SD.begin() was commented out so SD.open() never succeeds, and writes go to garbage.
// To re-enable: uncomment SD.begin(4) below, add proper error handling, and set USE_SD_LOGGING 1.
#define USE_SD_LOGGING 0

#if USE_SD_LOGGING
#include <SD.h>
#endif

#if DEBUG == 1 && !defined(__UNO__)
#include "Logger.h"
#endif

#define COUNT_HIT 200
int my_counter = 0;

//int IEC_ATN_IN = A5;
//int IEC_RESET_IN = A4;
//int IEC_CLK_IN = A3;
//int IEC_CLK_OUT = A2;
//int IEC_DATA_IN = A1;
//int IEC_DATA_OUT = A0;
//
//int SPI_MOSI = 11;
//int SPI_MISO = 12;
//int SPI_CLK = 13;
//int CS_WIZ = 10;
//int CS_FLASH = 9;

boolean statuses[4];


byte mac[6];

ModemBase modem; 
EthernetClient client;
EthernetServer EthServer(PORT_NUMER);
W5100Bridge bridge;

#if USE_SD_LOGGING
File myLogFile;
#endif

int currentClient = MAX_SOCK_NUM;

char * getAddressBook(uint16_t address)                    //Create local version for spoof conversion
{
  static char result[91];
  for(int i=0; i < 90; ++i)
  {
    result[i] = EEPROM.read(address + i);
  }

  return result;
}

void logTransport()
{
#ifndef __UNO__
	if(!bridge.failure()) bridge.capture();
	const W5100Bridge::Snapshot &s = bridge.snapshot();
	Serial.print(F("BRIDGE end=")); Serial.print(bridge.failure() ? bridge.failure() : "hangup");
	Serial.print(F(" sock=")); Serial.print(bridge.socket());
	Serial.print(F(" SR=")); Serial.print(s.status, HEX);
	Serial.print(F(" IR=")); Serial.print(s.interrupts, HEX);
	Serial.print(F(" CR=")); Serial.print(s.command, HEX);
	Serial.print(F(" TX_FSR=")); Serial.print(s.free);
	Serial.print(F(" TX_RD=")); Serial.print(s.txRead, HEX);
	Serial.print(F(" TX_WR=")); Serial.print(s.txWrite, HEX);
	Serial.print(F(" RX_RSR=")); Serial.print(s.rxSize);
	Serial.print(F(" RX_RD=")); Serial.print(s.rxRead, HEX);
	Serial.print(F(" RX_WR=")); Serial.print(s.rxWrite, HEX);
	Serial.print(F(" queued=")); Serial.print(bridge.queued());
	Serial.print(F(" qmax=")); Serial.print(bridge.highWater());
	Serial.print(F(" uartmax=")); Serial.print(bridge.serialHighWater());
	Serial.print(F(" sent=")); Serial.print(bridge.sent());
	Serial.print(F(" received=")); Serial.print(bridge.received());
	Serial.print(F(" pointer_complete=")); Serial.println(bridge.pointerCompletions());
	Serial.print(F("BRIDGE pointer_adjusted=")); Serial.println(bridge.adjustedCompletions());
	Serial.print(F("BRIDGE flight_len=")); Serial.print(bridge.flightLength());
	Serial.print(F(" flight_end=")); Serial.print(bridge.flightEnd(), HEX);
	Serial.print(F(" pending_cmd=")); Serial.print(bridge.pendingCommand(), HEX);
	Serial.print(F(" send_age_ms=")); Serial.println(bridge.sendAge());
#endif
}

void disconnectClient(EthernetClient *client)
{
	logTransport();
	bridge.reset();
	currentClient = MAX_SOCK_NUM;
	if(client) client->stop();
#if USE_SD_LOGGING
	myLogFile.flush();
	myLogFile.close();
#endif
}

void dialout(char * host, ModemBase *modm)              //Take 2 - spoof intercept here instead
{
	char* index;
	uint16_t port = PORT_NUMER;
	char hostnamebuffer[81];
	char spoofbuf[91];

	memset(hostnamebuffer, 0, sizeof(hostnamebuffer));

	for(byte i=0; i<10; i++)                             //Spoof loops
	{
		strcpy(spoofbuf, getAddressBook(SPOOF_START + (i * SPOOF_LENGTH)));
		if (strcmp(host, spoofbuf) == 0)
		{
			strcpy(host, getAddressBook(ADDRESS_BOOK_START + (i * ADDRESS_BOOK_LENGTH)));  //Replace the number with the address
//			modm->println((String)"Spoofed full address = " + host);      //Check we have the spoofed address
		}
	}

//  modm->println("TEST");
//  modm->println(strstr(host, ":"));

	if((index = strstr(host, ":")) != NULL)
	{
		index[0] = '\0';
		port = atoi(index + 1);
//    modm->println((String)"New hostname = " + String(host) + "  - port = " + port);
	}

	strcpy(hostnamebuffer, host);

	client = EthernetClient();

//	if(hostname == "5551212")                     //Built in spoof!!
//	{
//		hostname = "qlink.lyonlabs.org";
//		port = 5190;
//	}

	int ret = 0;
	DNSClient dns;
	IPAddress remote_addr;
	//modem.println(hostnamebuffer);
	dns.begin(Ethernet.dnsServerIP());
	ret = dns.getHostByName(hostnamebuffer, remote_addr);

	if(ret == 1)
	{
		//modm->print(F("connecting to: "));
		//remote_addr.printTo(*modm);
		//modm->println();

		if(client.connect(remote_addr, port))
		{
			currentClient = client.getSock();
			bridge.begin(currentClient);
			modm->connectOut();
		}
		else
		{
			modm->println(F("NO ANSWER"));
		}
	}
	else
	{
		modm->println(F("COULD NOT RESOLVE HOSTNAME:"));
		modm->println(hostnamebuffer);
	}

}

void setup()
{

//	pinMode(IEC_ATN_IN, INPUT);
//	pinMode(IEC_RESET_IN, INPUT);
//	pinMode(IEC_DATA_IN, INPUT);
//	pinMode(IEC_CLK_IN, INPUT);
//	pinMode(IEC_DATA_OUT, OUTPUT);
//	pinMode(IEC_CLK_OUT, OUTPUT);
//
//	pinMode(SPI_MOSI, OUTPUT);
//	pinMode(SPI_MISO, INPUT);
//	pinMode(SPI_CLK, OUTPUT);
//	pinMode(CS_FLASH, OUTPUT);
//	pinMode(CS_WIZ, OUTPUT);

	pinMode(53, OUTPUT);
	digitalWrite(10, HIGH);
	pinMode(4, OUTPUT);
	digitalWrite(4, HIGH);
#ifndef __UNO__
	if(Serial) Serial.begin(115200);
	Serial.println(F("Hayesduino Lotus II async bridge v4"));
#endif

#ifdef __UNO__
	modem.begin(&Serial, &disconnectClient, &dialout);
#else
	Serial1.begin(2400);
	modem.begin(&Serial1, &disconnectClient, &dialout);
#endif

#if USE_SD_LOGGING
	//if(!SD.begin(4))
	//{
	//	Serial.println("Could not initialize SD card.  FREEZING.");
	//	//while(true);
	//}
#endif


	byte usedDHCP = 0;

	mac[0] = EEPROM.read(MAC_1);
	mac[1] = EEPROM.read(MAC_2);
	mac[2] = EEPROM.read(MAC_3);
	mac[3] = EEPROM.read(MAC_4);
	mac[4] = EEPROM.read(MAC_5);
	mac[5] = EEPROM.read(MAC_6);

	Serial.println("Before Ethernet.");
	if(EEPROM.read(USE_DHCP) != 0)
	{
		usedDHCP = 1;
		if(Ethernet.begin(mac) == 0)
		{
			modem.println(F("COULD NOT OBTAIN DHCP INFORMATION."));
		}
	}
	else
	{
		Ethernet.begin(mac, 
			IPAddress(
			EEPROM.read(LOCAL_IP_1), EEPROM.read(LOCAL_IP_2),
			EEPROM.read(LOCAL_IP_3), EEPROM.read(LOCAL_IP_4)),
			IPAddress(
			EEPROM.read(DNS_IP_1), EEPROM.read(DNS_IP_2),
			EEPROM.read(DNS_IP_3), EEPROM.read(DNS_IP_4)),
			IPAddress(
			EEPROM.read(GATEWAY_IP_1), EEPROM.read(GATEWAY_IP_2),
			EEPROM.read(GATEWAY_IP_3), EEPROM.read(GATEWAY_IP_4)));
	}

	Serial.println("Before EthServer.begin");
	EthServer.begin();
	Serial.println("After EthServer.begin");

	pinMode(STATUS_LED, OUTPUT);

	modem.println(usedDHCP == 1 ? F("USING DHCP") : F("STATIC IP"));

	modem.print(F("DNS SERVER: "));
	Ethernet.dnsServerIP().printTo(modem);
	modem.println();

	modem.print(F("GATEWAY   : "));
	Ethernet.gatewayIP().printTo(modem);
	modem.println();

	modem.print(F("LOCAL IP  : "));
	Ethernet.localIP().printTo(modem);
	Ethernet.localIP().printTo(Serial);
	modem.println();

#ifdef __MEGA__
	pinMode(POWER_LED, OUTPUT);
	digitalWrite(POWER_LED, HIGH);
#endif

	//modem.println(digitalRead(STATUS_LED));

#if USE_DISPLAY
  DisplaySetup();
  DisplayMenu();
#endif

}

//=========================== END SETUP =========================

#if DEBUG == 1
char buffer[41];
#endif

//=========================== LOOOOP =========================
//=========================== LOOOOP =========================

void loop()
{
#if USE_DISPLAY
  my_counter++; 
  if(my_counter == COUNT_HIT)
  {
    if (NeedTouch())readTouch();
    DisplaySwap(true); //Flash the LED
  }
  Debug(false); //Display touch information
#endif
	// Server housekeeping and its legacy synchronous writes must not run on
	// an active data socket. The bridge owns SEND/RECV until hang-up.
	if(currentClient == MAX_SOCK_NUM)
	{
		EthernetClient incoming = EthServer.connected();
		if(incoming)
		{
			client = incoming;
			currentClient = client.getSock();
			bridge.begin(currentClient);
			modem.connect(&client);
		}
	}

	if(currentClient != MAX_SOCK_NUM)
	{
		if(!bridge.poll(millis()))
		{
			modem.carrierLost(&client);
			return;
		}
#ifndef __UNO__
		// At most 56 ASCII bytes. Never wait for USB UART space in data mode.
		// Fields: time, flight length/end, hardware TX_WR/TX_RD, IR, CR, queue.
		if(bridge.diagnosticPending() && Serial.availableForWrite() >= 60)
		{
			const W5100Bridge::Snapshot &s = bridge.snapshot();
			if(bridge.diagnosticIsRecovery()) Serial.print(F("RECOVER "));
			else Serial.print(F("STALL "));
			Serial.print(s.time);
			Serial.print(' '); Serial.print(s.flightLength);
			Serial.print(' '); Serial.print(s.flightEnd, HEX);
			Serial.print(' '); Serial.print(s.txWrite, HEX);
			Serial.print(' '); Serial.print(s.txRead, HEX);
			Serial.print(' '); Serial.print(s.interrupts, HEX);
			Serial.print(' '); Serial.print(s.command, HEX);
			Serial.print(' '); Serial.println(s.queued);
			bridge.diagnosticTaken();
		}
#endif
		if(!client.connected())
		{
			modem.carrierLost(&client);
			return;
		}
		if(!modem.getIsCommandMode())
		{
			uint8_t batch[32];
			int capacity = min(modem.availableForWrite(), (int)sizeof(batch));
			if(capacity > 0)
			{
				int length = bridge.receive(batch, capacity, millis());
				if(length > 0) modem.write(batch, length);
			}
		}
	}

	if(modem.getIsRinging()) modem.setIsRinging(false);

#if USE_SD_LOGGING
	modem.processData(&client, &myLogFile, &bridge);
#else
	modem.processData(&client, NULL, &bridge);
#endif

	//digitalWrite(DCE_RTS, HIGH);

#if USE_DISPLAY
  //Test for touch screen a few times a second
  byte ts = getTouchStage();
 
  if (my_counter == COUNT_HIT)
  {
//    int tch = getPressure();
//    if(tch>0)processTouch();
    processTouch();
    my_counter=0;
    }
#endif

}

//void resetToModemDefaults()
//{
//	modem.resetToDefaults();
//}
