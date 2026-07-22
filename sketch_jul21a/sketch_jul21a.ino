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
Adafruit_NAU7802 nau;
HX711 hopperScale;
Servo gateServo;

bool motorNotRunning = true;
int32_t weight250gUSL = 39461;
int32_t weight250gLSL = 37901;

bool usingSinglePoint = false;

long hopperCalSum;
long hopperCalOffset;
long hopperUSL = 14961;
long hopperLSL = 14420;

char serialCommand;
bool newCommand = false;

float startMillis;
float endMillis;
float dispenseDuration;

// Servo angles for shut-off gate open/closed positions
int openPosition = 0;
int closedPosition = 60;


void setup() {
  Serial.begin(57600);

  if (! usingSinglePoint){
    hopperScale.begin(LOADCELL_DOUT_PIN, LOADCELL_SCK_PIN);
  }

  if (usingSinglePoint){
    Serial.println("NAU7802");
    if (! nau.begin()) {
      Serial.println("Failed to find NAU7802");
      while (1) delay(10);  // Don't proceed.
    }
    Serial.println("Found NAU7802");

    nau.setLDO(NAU7802_3V0);
    Serial.print("LDO voltage set to ");
    switch (nau.getLDO()) {
      case NAU7802_4V5:  Serial.println("4.5V"); break;
      case NAU7802_4V2:  Serial.println("4.2V"); break;
      case NAU7802_3V9:  Serial.println("3.9V"); break;
      case NAU7802_3V6:  Serial.println("3.6V"); break;
      case NAU7802_3V3:  Serial.println("3.3V"); break;
      case NAU7802_3V0:  Serial.println("3.0V"); break;
      case NAU7802_2V7:  Serial.println("2.7V"); break;
      case NAU7802_2V4:  Serial.println("2.4V"); break;
      case NAU7802_EXTERNAL:  Serial.println("External"); break;
    }

    nau.setGain(NAU7802_GAIN_128);
    Serial.print("Gain set to ");
    switch (nau.getGain()) {
      case NAU7802_GAIN_1:  Serial.println("1x"); break;
      case NAU7802_GAIN_2:  Serial.println("2x"); break;
      case NAU7802_GAIN_4:  Serial.println("4x"); break;
      case NAU7802_GAIN_8:  Serial.println("8x"); break;
      case NAU7802_GAIN_16:  Serial.println("16x"); break;
      case NAU7802_GAIN_32:  Serial.println("32x"); break;
      case NAU7802_GAIN_64:  Serial.println("64x"); break;
      case NAU7802_GAIN_128:  Serial.println("128x"); break;
    }

    nau.setRate(NAU7802_RATE_10SPS);
    Serial.print("Conversion rate set to ");
    switch (nau.getRate()) {
      case NAU7802_RATE_10SPS:  Serial.println("10 SPS"); break;
      case NAU7802_RATE_20SPS:  Serial.println("20 SPS"); break;
      case NAU7802_RATE_40SPS:  Serial.println("40 SPS"); break;
      case NAU7802_RATE_80SPS:  Serial.println("80 SPS"); break;
      case NAU7802_RATE_320SPS:  Serial.println("320 SPS"); break;
    }

    // Take 10 readings to flush out readings
    for (uint8_t i=0; i<10; i++) {
      while (! nau.available()) delay(1);
      nau.read();
    }

    while (! nau.calibrate(NAU7802_CALMOD_INTERNAL)) {
      Serial.println("Failed to calibrate internal offset, retrying!");
      delay(1000);
    }
    Serial.println("Calibrated internal offset");

    while (! nau.calibrate(NAU7802_CALMOD_OFFSET)) {
      Serial.println("Failed to calibrate system offset, retrying!");
      delay(1000);
    }
    Serial.println("Calibrated system offset");
  }


  startStopButton.begin();
  gateServo.attach(SERVO_PIN);
  gateServo.write(closedPosition);

  pinMode(RELAY_PIN, OUTPUT);
  pinMode(SERVO_PIN, OUTPUT);
  pinMode(MOTOR_BUTTON_PIN, INPUT);
}

void loop() {

  // Manually start / stop the motor
  if (startStopButton.pressed()){
    if(motorNotRunning){
      Serial.println("Button pressed, start grinding");

      // Zero the scale
      hopperScale.tare();
      gateServo.write(openPosition);
      delay(200);
      digitalWrite(RELAY_PIN, HIGH);
      motorNotRunning = !motorNotRunning;
    } else if(!motorNotRunning){
      Serial.println("Button pressed, stop grinding");
      digitalWrite(RELAY_PIN, LOW);
      motorNotRunning = !motorNotRunning;
    }
  }

  if (Serial.available() > 0) {
    if(motorNotRunning){
      Serial.println("Command sent, start grinding");

      // Zero the scale
      hopperScale.tare();
      gateServo.write(openPosition);
      delay(200);
      digitalWrite(RELAY_PIN, HIGH);
      startMillis = millis();
      motorNotRunning = !motorNotRunning;
      Serial.end();
      Serial.begin(57600);
    }
  }

  while(! motorNotRunning){
    
    int32_t weighSum = 0;
    int32_t currentAvg = 0;
    long subtractedMass = 0;

    // Turn off motor if button is pressed
    if (startStopButton.pressed()){
      Serial.println("Button pressed, stop grinding");
      digitalWrite(RELAY_PIN, LOW);
      gateServo.write(closedPosition);
      motorNotRunning = !motorNotRunning;
    }

    // Using single-point load cell for additive weighing:
    if (usingSinglePoint){
      while (! nau.available()) {
      delay(1);
      }
      for (int i=0; i < 10; i++) {
        int32_t val = abs(nau.read());
        weighSum += val;
      }
      Serial.print("current sum is "); Serial.println(weighSum);

      currentAvg = weighSum / 10;
      Serial.print("current average is "); Serial.println(currentAvg);

      if (currentAvg >= weight250gLSL){
        digitalWrite(RELAY_PIN, LOW);
        motorNotRunning = !motorNotRunning;
        delay(250);
        if (currentAvg >= weight250gLSL){
          Serial.println("weight target reached");
        } else {
          digitalWrite(RELAY_PIN, HIGH);
          motorNotRunning = !motorNotRunning;
        }
      }

    // Using full-hopper scale for subtractive weighing:
    } else {
      Serial.println(hopperScale.get_value(3));
      subtractedMass += hopperScale.get_value(10);
      if (subtractedMass >= hopperLSL){

        // Stop auger motor and close shut-off gate
        digitalWrite(RELAY_PIN, LOW);
        gateServo.write(closedPosition);
        endMillis = millis();

        // Delay to let product settle
        delay(250);

        // Shut down dispenser if weight target has still been
        // reached after settling period
        if (subtractedMass >= hopperLSL){
          dispenseDuration = (endMillis - startMillis) / 1000;
          Serial.print("Weight target reached in ");
          Serial.print(dispenseDuration);
          Serial.println(" seconds.");
          Serial.println(subtractedMass);
          motorNotRunning = !motorNotRunning;
        } else {

          // Re-activate dispenser if weight target has not been
          // reached after settling period
          digitalWrite(RELAY_PIN, HIGH);
          gateServo.write(openPosition);
          motorNotRunning = !motorNotRunning;
        }
      }
    }
  }	
}
