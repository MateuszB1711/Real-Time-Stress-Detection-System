//BIBLIOTEKI ARDUINO ORAZ MODUŁÓW//
#include <BluetoothSerial.h>
#include <SPI.h>
#include <Wire.h>
#include "MAX30105.h"
#include "heartRate.h"
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

//KONFIGURACJA PRZESYŁU BLUETOOTH//
BluetoothSerial SerialBT;

//KONFIGURACJA WYŚWIETLACZA OLED//
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET     -1
#define SCREEN_ADDRESS 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

//KONFIGURACJA CZUJNIKA TĘTNA//
MAX30105 particleSensor;

//ZMIENNE ALGORYTMU LICZĄCEGO TĘTNO//
const byte RATE_SIZE = 4;
byte rates[RATE_SIZE];
byte rateSpot = 0;
long lastBeat = 0; 
float beatsPerMinute;
int beatAvg;

//ZMIENNE ALGORYTMU LICZĄCEGO GSR//
const int GSR=A0;
int sensorValue=0;
int gsr_average=0;

//WARTOŚCI PROGÓW PARAMETRÓW//
const int GSR_THRESHOLD = 3000;
const int BPM_THRESHOLD = 85;

//CZASOWE PROGI OCZEKIWANIA NA ZMIENNE PARAMETRY I ZMIENNE STANU//
const unsigned long STRESS_DETECTION_TIME = 5000;
const unsigned long STRESS_CONFIRM_TIME = 15000;
unsigned long stressStartTime = 0;
unsigned long confirmStartTime = 0;
bool stressDetected = false;
bool escalatedAlert = false;

//ZMIENNE MASZYNY STANU URUCHAMIAJĄCACEJ SYSTEM//
enum SetupState {
  INIT_DISPLAY,
  INIT_MAX30105,
  INIT_GSR,
  WAIT_FOR_BLUETOOTH,
  SETUP_COMPLETE
};

//ZMIENNE MASZYNY STANU//
SetupState currentState = INIT_DISPLAY;
bool userDetected = false;

//FUNKCJA INICJALIZACYJNA PROGRAM//
void setup()
{
  //INICJALIZACJA KOMUNIKACJI Z PORTEM SZEREGOWYM//
  Serial.begin(115200);
  delay(2000);

  //INICJALIZACJA PARAMETRÓW WYŚWIETLANIA OLED//
  Serial.println("Inicjalizacja...");
  display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS);
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.display();
  
  //MASZYNA STANU//
  while (currentState != SETUP_COMPLETE) {
    switch (currentState) {

      //URUCHAMIANIE WYŚWIETLACZA OLED//
      case INIT_DISPLAY:
        Serial.println("Sprawdzam OLED..."); 
        delay(2000);
        if (display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
          Serial.println("OLED OK");
          display.println("");
          display.display();
          delay(2000);
          currentState = INIT_MAX30105;
        } else {
          Serial.println("Błąd wyświetlacza OLED. Sprawdź połączenie.");
          while (true);
        }
        break;

      //URUCHAMIANIE CZUJNIKA TĘTNA//
      case INIT_MAX30105:
        Serial.println("Sprawdzam MAX30102..."); 
        display.clearDisplay();
        display.setCursor(0, 0);
        display.println("Sprawdzam MAX30102...");
        display.display();
        delay(2000);
        if (particleSensor.begin(Wire, I2C_SPEED_FAST)) {
          particleSensor.setup();
          particleSensor.setPulseAmplitudeRed(0x0D);
          particleSensor.setPulseAmplitudeGreen(0);
          Serial.println("MAX30105 OK");
          display.println("MAX30105 OK");
          display.display();
          delay(2000);
          currentState = INIT_GSR;
        } else {
          Serial.println("Błąd MAX30105. Sprawdź połączenie.");
          display.println("Błąd MAX30105");
          display.display();
          while (true);
        }
        break;

      //URUCHAMIANIE CZUJNIKA GSR//
      case INIT_GSR:
        Serial.println("Sprawdzam GSR...");
        display.clearDisplay();
        display.setCursor(0, 0);
        display.println("Sprawdzam GSR...");
        display.display();
        delay(2000);
        sensorValue = analogRead(GSR);
        if (sensorValue >= 0 && sensorValue <= 4096) {
          Serial.println("Czujnik GSR OK");
          display.println("GSR OK");
          display.display();
          delay(2000);
          currentState = WAIT_FOR_BLUETOOTH;
        } else {
          Serial.println("Błąd GSR. Sprawdź połączenie.");
          display.println("Błąd GSR");
          display.display();
          while (true);
        }
        break;

      //URUCHAMIANIE KOMUNIKACJI BLUETOOTH//
      case WAIT_FOR_BLUETOOTH:
        Serial.println("Czekam na połączenie Bluetooth...");
        display.clearDisplay();
        display.setCursor(0, 0);
        display.println("Czekam na Bluetooth  ...");
        display.display();
        delay(2000);
        //OCZEKIWANIE NA POŁĄCZENIE BLUETOOTH//
        if (SerialBT.begin("ESP32_Device") && SerialBT.hasClient()) {
          Serial.println("Połączenie Bluetooth nawiązane!");
          display.println("Wykryto Bluetooth!");
          display.display();
          delay(2000);
          currentState = SETUP_COMPLETE;
        }
        break;

      //INFORMACJA O GOTOWOŚCI SYSTEMU DO POMIARÓW//
      case SETUP_COMPLETE:
        Serial.println("System gotowy do pracy.");
        display.clearDisplay();
        display.setCursor(0, 0);
        display.println("System gotowy.");
        display.display();
        delay(2000);
        break;
    }
  }
}

//ZAPĘTLONA FUNKCJA POMIARU, OBLICZANIA I WYŚWIETLANIA WYNIKÓW //
void loop()
{
  long irValue = particleSensor.getIR();

  //WYKRYWANIE OBECNOŚCI UŻYTKOWNIKA//
  if (checkForBeat(irValue) == true)
  {

    //OBLICZANIE TĘTNA//
    long delta = millis() - lastBeat;
    lastBeat = millis();
    beatsPerMinute = 60 / (delta / 1000.0);
    if (beatsPerMinute < 255 && beatsPerMinute > 20)
    {
      rates[rateSpot++] = (byte)beatsPerMinute; 
      rateSpot %= RATE_SIZE; 
      beatAvg = 0;
      for (byte x = 0 ; x < RATE_SIZE ; x++)
        beatAvg += rates[x];
      beatAvg /= RATE_SIZE;
    }

    //OBLICZANIE OPORU SKÓRY//
    long sum=0;
    for(int i=0;i<20;i++)           
      {
      sensorValue=analogRead(GSR);
      sum += sensorValue;
      delay(5);
      }
    gsr_average = sum/20;
  }

  //KOMUNIKATY POZIOMU STRESU//
  String stressMessage = "";
  if (beatAvg > BPM_THRESHOLD && gsr_average < GSR_THRESHOLD) {
    if (stressStartTime == 0) stressStartTime = millis();
    if (!stressDetected && millis() - stressStartTime >= STRESS_DETECTION_TIME) {
      stressDetected = true;
      confirmStartTime = millis();
    }
    if (stressDetected && !escalatedAlert && millis() - confirmStartTime >= STRESS_CONFIRM_TIME) {
      escalatedAlert = true;
    }
    if (stressDetected) {
      stressMessage = escalatedAlert ? "Przerwa!!!" : "Stres!";
    }
  } else {
    stressStartTime = 0;
    confirmStartTime = 0;
    stressDetected = false;
    escalatedAlert = false;
  }

  //wYŚWIETLANIE WYNIKÓW W MONITORZE PORTU SZEREGOWEGO
  Serial.print("IR=");
  Serial.print(irValue);
  Serial.print(", BPM=");
  Serial.print(beatsPerMinute);
  Serial.print(", Avg BPM=");
  Serial.print(beatAvg);
  Serial.print(", GSR=");
  Serial.print(gsr_average);
  if (irValue < 50000)
    Serial.print(" Nie wykryto tętna?");
  Serial.println();

  //ZMIENNE I FUNKCJA SYNCHRONIZACJI CZASOWEJ
  unsigned long currentMillis = millis();
  static unsigned long previousMillis = 0;

  //WYŚWIETLANIE INFORMACJI NA WYŚWIETLACZU OLED
  if (currentMillis - previousMillis >= 50) { 
    previousMillis = currentMillis;
    display.clearDisplay();
    display.setTextSize(2);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.print("BPM: ");
    display.println(beatAvg);
    display.print("GSR: ");
    display.println(gsr_average);
    if (irValue < 50000) {
      display.setTextSize(2);
      display.setCursor(0, 40);
      display.println("Opaska?");
      stressMessage = ""; 
    } else {
      if (!stressMessage.isEmpty()) {
        display.setTextSize(2);
        display.setCursor(0, 40);
        display.println(stressMessage);
      }
    }
    display.display();

    //PRZESYŁ WYNIKÓW ZA POMOCĄ BLUETOOTH
    SerialBT.print(beatAvg);
    SerialBT.print(",");
    SerialBT.print(gsr_average);
    SerialBT.print(",");
    if (irValue < 50000) {
      SerialBT.print("Opaska?");
      stressMessage = "";  
    } else {
      if (!stressMessage.isEmpty()) {
        SerialBT.print(stressMessage);
      }
    }
    SerialBT.print(",");
  }
}


