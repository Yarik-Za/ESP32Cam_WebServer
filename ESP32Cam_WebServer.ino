#include <Arduino.h>

void setup()
{
    Serial.begin(115200);
    delay(500);

    Serial.println();
    Serial.println("ESP32-CAM project initialized");
}

void loop()
{
    delay(1000);
}