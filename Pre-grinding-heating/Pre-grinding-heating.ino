#include <Adafruit_NAU7802.h>
#include "HX711.h"
#include <Button.h>
#include <Servo.h>

#define RELAY_PIN            2
#define HEATER_RELAY_PIN     4   // Relay output pin for heating elements
#define SERVO_PIN            3
#define MOTOR_BUTTON_PIN     5
#define LOADCELL_DOUT_PIN    A4
#define LOADCELL_SCK_PIN     13

Button startStopButton(MOTOR_BUTTON_PIN);
HX711 hopperScale;
Servo gateServo;

bool motorNotRunning = true;
bool isHeating       = false;   // Heating cycle state flag

// SUBTRACTIVE DISPENSING TARGET & CALIBRATION
const float TARGET_DISPENSE_WEIGHT_G = 250.0; // Target grams to remove from hopper
const float CALIBRATION_FACTOR       = 55.0;  // Calibrated scale factor

// HEATING ELEMENT CONFIGURATION
const unsigned long HEATING_DURATION_MS = 5000; // Set heating duration in milliseconds (e.g., 5000 ms = 5 seconds)

// DIGITAL LOW-PASS FILTER SETTINGS
float alpha = 0.08;           // Filter smoothing (0.05 = heavy filtering, 0.4 = fast reaction)
float filteredDispensedGrams = 0.0;

// Servo positions for shut-off gate
int openPosition   = 30;
int closedPosition = 270;

float startMillis;
float endMillis;
float dispenseDuration;
unsigned long heatingStartMillis = 0;

void setup() {
  Serial.begin(57600);

  // Initialize HX711 Hopper Scale
  hopperScale.begin(LOADCELL_DOUT_PIN, LOADCELL_SCK_PIN);
  hopperScale.set_scale(CALIBRATION_FACTOR);

  startStopButton.begin();
  
  gateServo.attach(SERVO_PIN);
  gateServo.write(closedPosition); // Ensure gate is closed on boot

  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);    // Ensure auger motor is off on boot

  pinMode(HEATER_RELAY_PIN, OUTPUT);
  digitalWrite(HEATER_RELAY_PIN, LOW); // Ensure heating element is off on boot
  
  Serial.println(">>> Subtractive Dosing System with Heating Cycle Ready <<<");
}

void loop() {

  // --- START DISPENSING TRIGGER (Button Press or Serial Command) ---
  if (startStopButton.pressed() || Serial.available() > 0) {
    
    // Clear any serial input characters
    if (Serial.available() > 0) {
      while (Serial.available()) Serial.read(); 
    }

    if (motorNotRunning && !isHeating) {
      Serial.println(">>> STARTING SUBTRACTIVE DISPENSE (250g Target) <<<");

      // 1. Zero/Tare the scale with the full hopper weight (averaged over 20 samples)
      hopperScale.tare(20);
      filteredDispensedGrams = 0.0; // Reset filter state
      delay(100);

      // 2. Open shut-off gate & energize motor relay
      gateServo.write(openPosition);
      delay(200);
      digitalWrite(RELAY_PIN, HIGH);

      startMillis = millis();
      motorNotRunning = false;

    } else {
      // Manual Emergency Stop (Stops motor, closes gate, and turns off heating elements)
      Serial.println(">>> MANUAL ABORT: Stopping Dispenser & Heating <<<");
      digitalWrite(RELAY_PIN, LOW);
      digitalWrite(HEATER_RELAY_PIN, LOW);
      gateServo.write(closedPosition);
      motorNotRunning = true;
      isHeating = false;
    }
  }

  // --- ACTIVE SUBTRACTIVE DISPENSING LOOP ---
  if (!motorNotRunning) {
    if (hopperScale.is_ready()) {
      
      // Get averaged raw reading from HX711 (Negative = weight removed, Positive = weight added)
      float currentReading = hopperScale.get_units(3); 
      float rawDispensedGrams = 0.0;

      // STRICT SUBTRACTIVE CHECK: Only count if weight was REMOVED (negative scale value)
      if (currentReading < 0) {
        rawDispensedGrams = -currentReading; // Convert negative reading into positive grams removed
      } else {
        rawDispensedGrams = 0.0; // Ignore any weight added or zero-point positive noise
      }

      // Apply Exponential Moving Average (Low-Pass Filter)
      filteredDispensedGrams = (alpha * rawDispensedGrams) + ((1.0 - alpha) * filteredDispensedGrams);

      // Print live progress to Serial Plotter / Monitor
      Serial.print("Dispensed_g:");
      Serial.print(filteredDispensedGrams, 1);
      Serial.print("\tTarget_g:");
      Serial.println(TARGET_DISPENSE_WEIGHT_G);

      // --- CHECK IF 250g TARGET IS REACHED ---
      if (filteredDispensedGrams >= TARGET_DISPENSE_WEIGHT_G) {
        
        // 1. Instantly stop motor & close trap door
        digitalWrite(RELAY_PIN, LOW);
        gateServo.write(closedPosition);
        endMillis = millis();

        dispenseDuration = (endMillis - startMillis) / 1000.0;

        Serial.println("==========================================");
        Serial.print("TARGET REACHED! Dispensed: ");
        Serial.print(filteredDispensedGrams, 1);
        Serial.print(" g in ");
        Serial.print(dispenseDuration, 2);
        Serial.println(" seconds.");
        Serial.println("==========================================");

        motorNotRunning = true; // Dispensing complete

        // 2. Activate Heating Elements for set duration
        Serial.print(">>> ACTIVATING HEATING ELEMENTS for ");
        Serial.print(HEATING_DURATION_MS / 1000.0, 1);
        Serial.println(" seconds <<<");

        digitalWrite(HEATER_RELAY_PIN, HIGH);
        heatingStartMillis = millis();
        isHeating = true;
      }
    }
  }

  // --- HEATING ELEMENT TIMER (NON-BLOCKING) ---
  if (isHeating) {
    if (millis() - heatingStartMillis >= HEATING_DURATION_MS) {
      digitalWrite(HEATER_RELAY_PIN, LOW);
      isHeating = false;
      Serial.println(">>> HEATING CYCLE COMPLETE: Heating elements deactivated <<<");
    }
  }
}
