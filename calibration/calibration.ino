#include "HX711.h"

#define LOADCELL_DOUT_PIN  A4
#define LOADCELL_SCK_PIN   13  // Or whichever pin you connected SCK to

HX711 scale;

float calibration_factor = 53.0; // Starting guess—we will adjust this!

void setup() {
  Serial.begin(57600);
  Serial.println("==================================================");
  Serial.println("              HX711 Scale Calibration             ");
  Serial.println("==================================================");
  Serial.println("1. Clear the scale/hopper of all weight.");
  Serial.println("2. Place a known weight on the scale (e.g., 500g).");
  Serial.println("3. Send '+' or '-' in Serial Monitor to adjust calibration.");
  Serial.println("==================================================");

  scale.begin(LOADCELL_DOUT_PIN, LOADCELL_SCK_PIN);
  scale.set_scale();
  scale.tare(); // Zero the scale
  
  long zero_factor = scale.read_average(10);
  Serial.print("Zero factor (tare): ");
  Serial.println(zero_factor);
}

void loop() {
  scale.set_scale(calibration_factor);

  Serial.print("Reading: ");
  Serial.print(scale.get_units(5), 1); // Average of 5 readings
  Serial.print(" g");
  Serial.print("  |  Calibration Factor: ");
  Serial.println(calibration_factor);

  if (Serial.available()) {
    char temp = Serial.read();
    if (temp == '+' || temp == '=')
      calibration_factor += 1;
    else if (temp == '-' || temp == '_')
      calibration_factor -= 1;
    else if (temp == 'a')
      calibration_factor += 10;
    else if (temp == 'z')
      calibration_factor -= 10;
  }
}