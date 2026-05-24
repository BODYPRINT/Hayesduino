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

void disconnectClient(EthernetClient *client)
{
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

	delay(1000);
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
	Serial.println("Initialized serial.");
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
	if(currentClient != MAX_SOCK_NUM)
	{
		client = EthernetClient(currentClient);

		if(modem.getIsConnected() && !client.connected())
		{
			modem.disconnect(&client);
			return;
		}

		//if(!client.connected()) return;
		//else if(!modem.getIsConnected())
		//{
		//	client.println(F("modem in limbo. disconnecting."));
		//	client.stop();
		//	currentClient == MAX_SOCK_NUM;
		//}
	}

	unsigned char remoteIP[4];

	for(int i=0; i<4; ++i)
	{
		if(currentClient < MAX_SOCK_NUM
			&& i != currentClient 
			&& EthServer.connected(i))
		{
			EthernetClient *tempClient = new EthernetClient(i);


			tempClient->println(F("SYSTEM IS BUSY.  TRY AGAIN LATER."));
			tempClient->stop();
			delete tempClient;
		}
	}

	EthernetClient tempClient;
	if(
		(tempClient = EthServer.connected()) && 
		!modem.getIsConnected()
		)
	{
		delay(1000);
		if(EthServer.connected(tempClient.getSock()))
		{
			client = tempClient;
			currentClient = client.getSock();

			client.getRemoteIP(remoteIP);

#if USE_SD_LOGGING
			myLogFile = SD.open("bbs.log", FILE_WRITE);
			myLogFile.print(remoteIP[0]); myLogFile.print('.');
			myLogFile.print(remoteIP[1]); myLogFile.print('.');
			myLogFile.print(remoteIP[2]); myLogFile.print('.');
			myLogFile.print(remoteIP[3]); myLogFile.print('\n');
#endif

			modem.connect(&client);

			for(int i = 0; i < 25; ++i)
			{
				client.println(".");
			}
			client.println(F("CONNECTING TO SYSTEM."));
#if USE_SD_LOGGING
			myLogFile.println(F("CONNECTING TO SYSTEM."));
#endif
		}
	} 
	

	if(modem.getIsRinging())
	{
		modem.setIsRinging(false);
	}

	char inbound;

	if(client && client.connected())
	{
		if(!modem.getIsCommandMode() && client.available() > 0)
		{
			//digitalWrite(DCE_RTS, HIGH);
			inbound = client.read();

			modem.write(inbound);
#if USE_SD_LOGGING
			myLogFile.write(inbound);
#endif
			Serial.write(inbound);
		}  
		else if(!modem.getIsCommandMode() && client.available() == 0)
		{
			//digitalWrite(DCE_RTS, LOW);
		}
		else if(modem.getIsCommandMode() && client.available() > 0)
		{
			client.println(F("modem is in command mode."));
			modem.println(F("modem is in command mode."));
		}
	}
	else if(modem.getIsConnected() || 
		!modem.getIsCommandMode())
	{
		delay(5000);
		modem.disconnect(&client);
	}
	else if(!modem.getIsConnected() &&
		modem.getIsCommandMode())
	{
		//digitalWrite(DCE_RTS, LOW);
	}
	//else if(digitalRead(DTE_CTS) == HIGH)
	//{
	//	digitalWrite(DTE_RTS, LOW);
	//}

#if USE_SD_LOGGING
	modem.processData(&client, &myLogFile);
#else
	modem.processData(&client, NULL);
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
