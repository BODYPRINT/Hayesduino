/*
 * Hayesduino Signal Diagnostic Test
 * 
 * This sketch helps diagnose DTE/DCE signal wiring issues.
 * Upload to Arduino Mega, then use Serial Monitor at 115200 baud.
 * 
 * Use a multimeter to verify voltages on the TTL side of the converter.
 * TTL HIGH = ~5V, TTL LOW = ~0V
 */

// Pin definitions (matching your wiring)
#define PIN_RTS_FROM_COMPUTER  22  // Computer's RTS -> we should READ
#define PIN_DTR_FROM_COMPUTER  23  // Computer's DTR -> we should READ
#define PIN_RI_TO_COMPUTER     24  // Our RI -> we OUTPUT
#define PIN_DCD_TO_COMPUTER    25  // Our DCD -> we OUTPUT
#define PIN_CTS_TO_COMPUTER    27  // Our CTS -> we OUTPUT

// Serial for data (to Amiga via converter)
#define AMIGA_SERIAL Serial1      // Pins 18(RX)/19(TX) on Mega

void setup() {
  // USB Serial for debug output
  Serial.begin(115200);
  while (!Serial) { ; }
  
  Serial.println(F("=== Hayesduino Signal Diagnostic ==="));
  Serial.println(F(""));
  
  // Configure pins as we THINK they should be
  // (Arduino as DCE/Modem)
  pinMode(PIN_RTS_FROM_COMPUTER, INPUT_PULLUP);  // Read computer's RTS
  pinMode(PIN_DTR_FROM_COMPUTER, INPUT_PULLUP);  // Read computer's DTR
  pinMode(PIN_RI_TO_COMPUTER, OUTPUT);           // Output RI
  pinMode(PIN_DCD_TO_COMPUTER, OUTPUT);          // Output DCD
  pinMode(PIN_CTS_TO_COMPUTER, OUTPUT);          // Output CTS
  
  // Start with known states
  digitalWrite(PIN_RI_TO_COMPUTER, LOW);   // No ring
  digitalWrite(PIN_DCD_TO_COMPUTER, LOW);  // No carrier
  digitalWrite(PIN_CTS_TO_COMPUTER, HIGH); // Clear to send
  
  Serial.println(F("Pin configuration:"));
  Serial.println(F("  Pin 22 (RTS from computer): INPUT"));
  Serial.println(F("  Pin 23 (DTR from computer): INPUT"));
  Serial.println(F("  Pin 24 (RI to computer):    OUTPUT - LOW"));
  Serial.println(F("  Pin 25 (DCD to computer):   OUTPUT - LOW"));
  Serial.println(F("  Pin 27 (CTS to computer):   OUTPUT - HIGH"));
  Serial.println(F(""));
  Serial.println(F("Commands:"));
  Serial.println(F("  r - Read all input signals"));
  Serial.println(F("  1 - Toggle DCD HIGH (carrier on)"));
  Serial.println(F("  0 - Toggle DCD LOW (carrier off)"));
  Serial.println(F("  c - Toggle CTS"));
  Serial.println(F("  i - Toggle RI (ring)"));
  Serial.println(F("  t - Test pattern on all outputs"));
  Serial.println(F(""));
}

bool dcd_state = LOW;
bool cts_state = HIGH;
bool ri_state = LOW;

void readInputs() {
  int rts = digitalRead(PIN_RTS_FROM_COMPUTER);
  int dtr = digitalRead(PIN_DTR_FROM_COMPUTER);
  
  Serial.println(F("--- Input Signal States ---"));
  Serial.print(F("  Pin 22 (RTS from computer): "));
  Serial.println(rts ? "HIGH" : "LOW");
  Serial.print(F("  Pin 23 (DTR from computer): "));
  Serial.println(dtr ? "HIGH" : "LOW");
  Serial.println(F(""));
  Serial.println(F("If computer is ON and terminal open:"));
  Serial.println(F("  RTS should be HIGH when computer wants to send"));
  Serial.println(F("  DTR should be HIGH when computer/terminal is ready"));
}

void printOutputStates() {
  Serial.println(F("--- Output Signal States ---"));
  Serial.print(F("  Pin 24 (RI):  ")); Serial.println(ri_state ? "HIGH" : "LOW");
  Serial.print(F("  Pin 25 (DCD): ")); Serial.println(dcd_state ? "HIGH" : "LOW");
  Serial.print(F("  Pin 27 (CTS): ")); Serial.println(cts_state ? "HIGH" : "LOW");
  Serial.println(F(""));
  Serial.println(F("Measure with multimeter on TTL side of converter:"));
  Serial.println(F("  HIGH = ~5V, LOW = ~0V"));
}

void testPattern() {
  Serial.println(F("Running test pattern... (watch with multimeter)"));
  
  for (int i = 0; i < 3; i++) {
    Serial.println(F("  All HIGH"));
    digitalWrite(PIN_RI_TO_COMPUTER, HIGH);
    digitalWrite(PIN_DCD_TO_COMPUTER, HIGH);
    digitalWrite(PIN_CTS_TO_COMPUTER, HIGH);
    delay(1000);
    
    Serial.println(F("  All LOW"));
    digitalWrite(PIN_RI_TO_COMPUTER, LOW);
    digitalWrite(PIN_DCD_TO_COMPUTER, LOW);
    digitalWrite(PIN_CTS_TO_COMPUTER, LOW);
    delay(1000);
  }
  
  // Restore previous states
  digitalWrite(PIN_RI_TO_COMPUTER, ri_state);
  digitalWrite(PIN_DCD_TO_COMPUTER, dcd_state);
  digitalWrite(PIN_CTS_TO_COMPUTER, cts_state);
  
  Serial.println(F("Test pattern complete."));
}

void loop() {
  if (Serial.available()) {
    char cmd = Serial.read();
    
    switch (cmd) {
      case 'r':
      case 'R':
        readInputs();
        printOutputStates();
        break;
        
      case '1':
        dcd_state = HIGH;
        digitalWrite(PIN_DCD_TO_COMPUTER, HIGH);
        Serial.println(F("DCD set HIGH (carrier detected)"));
        Serial.println(F("  -> Measure Pin 25 / converter DCD: should be ~5V"));
        break;
        
      case '0':
        dcd_state = LOW;
        digitalWrite(PIN_DCD_TO_COMPUTER, LOW);
        Serial.println(F("DCD set LOW (no carrier)"));
        Serial.println(F("  -> Measure Pin 25 / converter DCD: should be ~0V"));
        break;
        
      case 'c':
      case 'C':
        cts_state = !cts_state;
        digitalWrite(PIN_CTS_TO_COMPUTER, cts_state);
        Serial.print(F("CTS toggled to: "));
        Serial.println(cts_state ? "HIGH (clear to send)" : "LOW (stop sending)");
        Serial.print(F("  -> Measure Pin 27 / converter CTS: should be "));
        Serial.println(cts_state ? "~5V" : "~0V");
        break;
        
      case 'i':
      case 'I':
        ri_state = !ri_state;
        digitalWrite(PIN_RI_TO_COMPUTER, ri_state);
        Serial.print(F("RI toggled to: "));
        Serial.println(ri_state ? "HIGH (ringing)" : "LOW (not ringing)");
        break;
        
      case 't':
      case 'T':
        testPattern();
        break;
    }
  }
  
  // Continuously monitor inputs and print if they change
  static int last_rts = -1;
  static int last_dtr = -1;
  
  int rts = digitalRead(PIN_RTS_FROM_COMPUTER);
  int dtr = digitalRead(PIN_DTR_FROM_COMPUTER);
  
  if (rts != last_rts) {
    Serial.print(F("** RTS changed to: "));
    Serial.println(rts ? "HIGH" : "LOW");
    last_rts = rts;
  }
  
  if (dtr != last_dtr) {
    Serial.print(F("** DTR changed to: "));
    Serial.println(dtr ? "HIGH" : "LOW");
    last_dtr = dtr;
  }
  
  delay(100);
}
