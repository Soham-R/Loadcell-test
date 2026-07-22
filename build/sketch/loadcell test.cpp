#line 1 "C:\\CAD\\Summer\\Pre-grinding\\loadcell test.cpp"
#if defined(__has_include) && __has_include("HX711.h")
#include "HX711.h"
#else
// HX711 library header not found in include paths. Provide a lightweight stub
// so the sketch still parses in environments where the library is missing.
class HX711 {
public:
  void begin(int, int) {}
  void set_scale(float) {}
  void tare() {}
  bool is_ready() { return false; }
  float get_units(int) { return 0.0f; }
};
#endif

// Pin Definitions
const int HX711_DOUT_PIN = A3;
const int HX711_SCK_PIN  = A2;  // Moved off Pin 13
const int BUTTON_PIN     = 5;

HX711 scale;

// Calibration & Filter Parameters
float calibration_factor = -405.0; // Adjust this value based on your scale calibration
float alpha = 0.2;                 // Smoothing factor (0.01 = heavy smoothing, 0.9 = fast/noisy)
float filtered_weight = 0.0;

void setup() {
  Serial.begin(115200);
  
  pinMode(BUTTON_PIN, INPUT_PULLUP); // Use internal pull-up resistor
  
  scale.begin(HX711_DOUT_PIN, HX711_SCK_PIN);
  scale.set_scale(calibration_factor);
  scale.tare(); // Reset scale to 0

  Serial.println("HX711 Subtractive Dosing Scale Initialized");
}

void loop() {
  if (scale.is_ready()) {
    // Read raw weight from HX711
    float raw_weight = scale.get_units(1); 

    // Exponential Moving Average (IIR Low-Pass Filter)
    filtered_weight = (alpha * raw_weight) + ((1.0 - alpha) * filtered_weight);

    // Print values to Serial Plotter / Monitor
    Serial.print("Raw:");
    Serial.print(raw_weight);
    Serial.print(" ");
    Serial.print("Filtered:");
    Serial.println(filtered_weight);
  }

  // Example button check
  if (digitalRead(BUTTON_PIN) == LOW) {
    scale.tare(); // Zero the scale on button press
    delay(300);   // Simple debounce
  }
}