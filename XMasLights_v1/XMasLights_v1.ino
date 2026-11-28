#include "FastLED.h"

// Web Libraries
#include "WiFi.h"
#include "ESPAsyncWebServer.h"
#include "SPIFFS.h"

FASTLED_USING_NAMESPACE

// FastLED "100-lines-of-code" demo reel, showing just a few 
// of the kinds of animation patterns you can quickly and easily 
// compose using FastLED.  
//
// This example also shows one easy way to define multiple 
// animations patterns and have them automatically rotate.
//
// -Mark Kriegsman, December 2014

#if defined(FASTLED_VERSION) && (FASTLED_VERSION < 3001000)
#warning "Requires FastLED 3.1 or later; check github for latest code."
#endif

#define DATA_PIN    19
//#define CLK_PIN   4
#define LED_TYPE    WS2811
#define COLOR_ORDER GRB
#define NUM_LEDS    100
CRGB leds[NUM_LEDS];

#define BRIGHTNESS          60
#define FRAMES_PER_SECOND  120

// -- The core to run FastLED.show()
#define FASTLED_SHOW_CORE 0

// -- Task handles for use in the notifications
static TaskHandle_t FastLEDshowTaskHandle = 0;
static TaskHandle_t userTaskHandle = 0;

const char* ssid = "RockPile2";
const char* password = "jeanertron5000";

// Set LED GPIO
const int ledPin = 2;

// Create AsyncWebServer object on port 80
AsyncWebServer server(80);

bool ledsOn = false;

const int maxMinutes = 30; // 300 = 5 hours
int tenMinuteCounts = 0; // counter of 10 minute intervals the lights have been on

// List of patterns to cycle through.  Each is defined as a separate function below.
typedef void (*SimplePatternList[])();
SimplePatternList gPatterns = { rainbow, rainbowWithGlitter, confetti, sinelon, juggle, bpm, redGreen };
const int numPatterns = 7;
String gPatternsNames[numPatterns] = { "rainbow", "rainbowWithGlitter", "confetti", "sinelon", "juggle", "bpm", "redGreen" };

int gCurrentPatternNumber = 0; // Index number of which pattern is current
uint8_t gHue = 0; // rotating "base color" used by many of the patterns


/** show() for ESP32
 *  Call this function instead of FastLED.show(). It signals core 0 to issue a show, 
 *  then waits for a notification that it is done.
 */
void FastLEDshowESP32()
{
  if (userTaskHandle == 0) {
    // -- Store the handle of the current task, so that the show task can
    //    notify it when it's done
    userTaskHandle = xTaskGetCurrentTaskHandle();

    // -- Trigger the show task
    xTaskNotifyGive(FastLEDshowTaskHandle);

    // -- Wait to be notified that it's done
    const TickType_t xMaxBlockTime = pdMS_TO_TICKS( 200 );
    ulTaskNotifyTake(pdTRUE, xMaxBlockTime);
    userTaskHandle = 0;
  }
}

/** show Task
 *  This function runs on core 0 and just waits for requests to call FastLED.show()
 */
void FastLEDshowTask(void *pvParameters)
{
  // -- Run forever...
  for(;;) {
    // -- Wait for the trigger
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    // -- Do the show (synchronously)
    FastLED.show();

    // -- Notify the calling task
    xTaskNotifyGive(userTaskHandle);
  }
}



// Replaces placeholder with LED state value
String processor(const String& var){
  Serial.println(var);
  if(var == "STATE"){
    Serial.println(gPatternsNames[gCurrentPatternNumber]);
    return gPatternsNames[gCurrentPatternNumber];
  }
  return String();
}


int readFile() {
  Serial.println("Reading pattern from file");
  File theFile = SPIFFS.open("/cycle.txt", "r");
  int retVal = numPatterns;

  if(!theFile) {
    Serial.println("failed to open file");
    // TODO: create file
  } else {
    int count = 0;
    String line;
    while(theFile.available()) {
      line = theFile.readStringUntil('\n');
      Serial.print("Read from file: ");

      if(count == 0) {
        retVal = line.toInt(); 
        Serial.print("Program Number: "); 
        Serial.println(retVal);
      } else if(count == 1) {
        Serial.print("Minute Counts: ");
        tenMinuteCounts = line.toInt();
        Serial.print(tenMinuteCounts);
        Serial.println("");
      } else {
        break;  
      }
      count++;
    }
    theFile.close();
  }
  return retVal;
}


void writeFile() {
  Serial.println("Writing pattern to file");
  
  int writeValue;
  if(ledsOn) {
    writeValue = gCurrentPatternNumber;
  } else {
    writeValue = numPatterns;
  }
  
  File theFile = SPIFFS.open("/cycle.txt", "w");

  if(!theFile) {
    Serial.println("failed to open file");
  } else {
    theFile.println(writeValue);
    theFile.println(tenMinuteCounts);
    theFile.println();
    theFile.close();
    Serial.print("Wrote to file: ");
    Serial.println(gCurrentPatternNumber);
    Serial.println(tenMinuteCounts);
  }
}


void setup() {
  delay(3000); // 3 second delay for recovery
  Serial.begin(115200);

  Serial.println("Starting Christmas Light Controller");
  
  pinMode(ledPin, OUTPUT);

  // Initialize SPIFFS
  Serial.println("Initializing SPIFFS");
  if(!SPIFFS.begin(true)){
    Serial.println("An Error has occurred while mounting SPIFFS");
    return;
  }

  // Connect to Wi-Fi
  Serial.print("Connecting to WiFi");
  WiFi.begin(ssid, password);
  int wifiCount = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(1000);
    Serial.print(".");
    digitalWrite(ledPin, HIGH);
    if(wifiCount > 10) {
      Serial.println("Failed to connect. Restarting ESP32.");
      ESP.restart();
    }
    wifiCount++;
  }
  Serial.println("");
  digitalWrite(ledPin, LOW);
  
  // Print ESP32 Local IP Address
  Serial.println(WiFi.localIP());

  // Read from file
  int patternNumberFromFile = readFile();
  if(patternNumberFromFile != numPatterns) {
    gCurrentPatternNumber = patternNumberFromFile;
    ledsOn = true;
  }


    // Route for root / web page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    request->send(SPIFFS, "/index.html", String(), false, processor);
  });
  
  // Route to load style.css file
  server.on("/style.css", HTTP_GET, [](AsyncWebServerRequest *request){
    request->send(SPIFFS, "/style.css", "text/css");
  });

  // Route to set Lights to On
  server.on("/on", HTTP_GET, [](AsyncWebServerRequest *request){
    gPatterns[gCurrentPatternNumber](); 
    ledsOn = true;
    tenMinuteCounts = 0;
    request->send(SPIFFS, "/index.html", String(), false, processor);
  });
  
  // Route to set Lights to Off
  server.on("/off", HTTP_GET, [](AsyncWebServerRequest *request){
    turnLedsOff();
    request->send(SPIFFS, "/index.html", String(), false, processor);
  });

  // Route to set next pattern
  server.on("/next", HTTP_GET, [](AsyncWebServerRequest *request){
    nextPattern();
    tenMinuteCounts = 0;
    request->send(SPIFFS, "/index.html", String(), false, processor);
  });

  // Route to set previous pattern
  server.on("/prev", HTTP_GET, [](AsyncWebServerRequest *request){
    previousPattern();
    tenMinuteCounts = 0;   
    request->send(SPIFFS, "/index.html", String(), false, processor);
  });

  // Start web server
  server.begin();
  
  
  // tell FastLED about the LED strip configuration
  FastLED.addLeds<LED_TYPE,DATA_PIN,COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);
  //FastLED.addLeds<LED_TYPE,DATA_PIN,CLK_PIN,COLOR_ORDER>(leds, NUM_LEDS).setCorrection(TypicalLEDStrip);

  // set master brightness control
  FastLED.setBrightness(BRIGHTNESS);

  int core = xPortGetCoreID();
  Serial.print("Main code running on core ");
  Serial.println(core);

  // -- Create the FastLED show task
  xTaskCreatePinnedToCore(
    FastLEDshowTask, 
    "FastLEDshowTask", 
    2048, 
    NULL, 
    2, 
    &FastLEDshowTaskHandle, 
    FASTLED_SHOW_CORE);    
} // End of setup()

  
void loop()
{
  // Call the current pattern function once, updating the 'leds' array
  if(ledsOn) {
    if(tenMinuteCounts > maxMinutes) {
      turnLedsOff();
    }
    gPatterns[gCurrentPatternNumber]();  
  } else {
    turnLedsOff();
  }

  // send the 'leds' array out to the actual LED strip
  FastLEDshowESP32();
  // FastLED.show();
  // insert a delay to keep the framerate modest
  FastLED.delay(1000/FRAMES_PER_SECOND); 

  // do some periodic updates
  EVERY_N_MILLISECONDS( 20 ) { gHue++; } // slowly cycle the "base color" through the rainbow
  EVERY_N_SECONDS( 600 ) { 
    tenMinuteCounts++;
    writeFile();
  } // updates periodically
}

#define ARRAY_SIZE(A) (sizeof(A) / sizeof((A)[0]))

void nextPattern()
{
  // add one to the current pattern number, and wrap around at the end
  gCurrentPatternNumber = (gCurrentPatternNumber + 1) % ARRAY_SIZE( gPatterns);
  writeFile();
}

void previousPattern()
{
  if(gCurrentPatternNumber == 0) {
    gCurrentPatternNumber = ARRAY_SIZE( gPatterns) -1;
  } else {
    gCurrentPatternNumber = gCurrentPatternNumber - 1;
  }
  writeFile();
}

void rainbow() 
{
  // FastLED's built-in rainbow generator
  fill_rainbow( leds, NUM_LEDS, gHue, 7);
}

void rainbowWithGlitter() 
{
  // built-in FastLED rainbow, plus some random sparkly glitter
  rainbow();
  addGlitter(80);
}

void addGlitter( fract8 chanceOfGlitter) 
{
  if( random8() < chanceOfGlitter) {
    leds[ random16(NUM_LEDS) ] += CRGB::White;
  }
}

void confetti() 
{
  // random colored speckles that blink in and fade smoothly
  fadeToBlackBy( leds, NUM_LEDS, 10);
  int pos = random16(NUM_LEDS);
  leds[pos] += CHSV( gHue + random8(64), 200, 255);
}

void sinelon()
{
  // a colored dot sweeping back and forth, with fading trails
  fadeToBlackBy( leds, NUM_LEDS, 20);
  int pos = beatsin16( 13, 0, NUM_LEDS-1 );
  leds[pos] += CHSV( gHue, 255, 192);
}

void bpm()
{
  // colored stripes pulsing at a defined Beats-Per-Minute (BPM)
  uint8_t BeatsPerMinute = 62;
  CRGBPalette16 palette = PartyColors_p;
  uint8_t beat = beatsin8( BeatsPerMinute, 64, 255);
  for( int i = 0; i < NUM_LEDS; i++) { //9948
    leds[i] = ColorFromPalette(palette, gHue+(i*2), beat-gHue+(i*10));
  }
}

void juggle() {
  // eight colored dots, weaving in and out of sync with each other
  fadeToBlackBy( leds, NUM_LEDS, 20);
  byte dothue = 0;
  for( int i = 0; i < 8; i++) {
    leds[beatsin16( i+7, 0, NUM_LEDS-1 )] |= CHSV(dothue, 200, 255);
    dothue += 32;
  }
}

void redGreen() {
  int k1 = seconds16() % 3;
  int k2 = k1 - 1;
  int k3 = abs(k2);
  for(int i = 0; i < NUM_LEDS; i++) {
    if(i%3 == k1){
      leds[i] = CRGB::Green;
    } else if(i%3 == k3){
      leds[i] = CRGB::Red;
    } else {
      leds[i] = CRGB::White;
    }
  }
}

void turnLedsOff() {
  for( int i = 0; i < NUM_LEDS; i++) {
    leds[i] = CRGB::Black;
  }
  if(ledsOn){
    ledsOn = false;
    writeFile();
  }
  tenMinuteCounts = 0;
}
