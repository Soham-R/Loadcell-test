#include <Adafruit_NAU7802.h>
#include "HX711.h"
#include <Button.h>
#include <Servo.h>

#define RELAY_PIN            2
#define SERVO_PIN            3
#define MOTOR_BUTTON_PIN     5
#define LOADCELL_DOUT_PIN    A4
#define LOADCELL_SCK_PIN     13

Button startStopButton(MOTOR_BUTTON_PIN);
HX711 hopperScale;
Servo gateServo;

bool motorNotRunning = true;

// SUBTRACTIVE DISPENSING TARGET & CALIBRATION
const float TARGET_DISPENSE_WEIGHT_G = 250.0; // Target grams to remove from hopper
const float CALIBRATION_FACTOR       = 55.0;  // Your calibrated scale factor

// DIGITAL LOW-PASS FILTER SETTINGS
float alpha = 0.2;            // Filter smoothing factor
float filteredDispensedGrams = 0.0;

// Servo positions for shut-off gate
int openPosition   = 0;
int closedPosition = 60;

float startMillis;
float endMillis;
float dispenseDuration;

void setup() {
  Serial.begin(57600);

  // Initialize HX711 Hopper Scale
  hopperScale.begin(LOADCELL_DOUT_PIN, LOADCELL_SCK_PIN);
  hopperScale.set_scale(CALIBRATION_FACTOR);

  startStopButton.begin();
  
  gateServo.attach(SERVO_PIN);
  gateServo.write(closedPosition); // Ensure gate is closed on boot

  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);    // Ensure auger motor (Pin 2) is OFF on boot
  
  Serial.println(">>> Subtractive Dosing System Ready <<<");
}

void loop() {

  // --- START DISPENSING TRIGGER (Button Press or Serial Command) ---
  if (startStopButton.pressed() || Serial.available() > 0) {
    
    // Clear any serial input characters
    if (Serial.available() > 0) {
      while (Serial.available()) Serial.read(); 
    }

    if (motorNotRunning) {
      Serial.println(">>> STARTING SUBTRACTIVE DISPENSE (250g Target) <<<");

      // 1. Zero/Tare the scale with full hopper weight
      hopperScale.tare();
      filteredDispensedGrams = 0.0; // Reset filter state
      delay(100);

      // 2. Open shut-off gate & energize motor relay on Pin 2
      gateServo.write(openPosition);
      delay(200);
      digitalWrite(RELAY_PIN, HIGH);

      startMillis = millis();
      motorNotRunning = false;

    } else {
      // Manual Emergency Stop
      Serial.println(">>> MANUAL ABORT: Stopping Motor & Closing Gate <<<");
      digitalWrite(RELAY_PIN, LOW);
      gateServo.write(closedPosition);
      motorNotRunning = true;
    }
  }

  // --- ACTIVE SUBTRACTIVE DISPENSING LOOP ---
  if (!motorNotRunning) {
    if (hopperScale.is_ready()) {
      
      // Get exact reading from HX711 (Negative = weight removed)
      float currentReading = hopperScale.get_units(1); 
      float rawDispensedGrams = 0.0;

      // Only count weight loss (ignore positive noise or weight additions)
      if (currentReading < 0) {
        rawDispensedGrams = -currentReading; // Convert negative reading to positive dispensed value
      } else {
        rawDispensedGrams = 0.0;
      }

      // Apply Exponential Moving Average (Low-Pass Filter)
      filteredDispensedGrams = (alpha * rawDispensedGrams) + ((1.0 - alpha) * filteredDispensedGrams);

      // Print live progress as positive count-up (0.0g -> 250.0g)
      Serial.print("Dispensed_g:");
      Serial.print(filteredDispensedGrams, 1);
      Serial.print("\tTarget_g:");
      Serial.println(TARGET_DISPENSE_WEIGHT_G);

      // --- CHECK IF 250g TARGET IS REACHED ---
      if (filteredDispensedGrams >= TARGET_DISPENSE_WEIGHT_G) {
        
        // Instantly stop auger motor on Pin 2 & close gate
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

        motorNotRunning = true; // Cycle complete
      }
    }
  }
}