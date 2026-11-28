// Cat food feeder
// based on some code from a guy on the internet
// v2, 3/14/14

#include <Servo.h>

#define PIN_SERVO 9
#define PIN_BUTTON 2
#define PIN_LED 6

Servo feedServo;

unsigned long feedIntervalFullMsec = 28800000; //28800000; // 8 hours
unsigned long feedIntervalMiniMsec = 1800000; // 1/2 hour

int feedRate = 102; // 105 = 90+15
int feedReversal = 75; // 90-20
int feedTimeFullCount = 10;
int feedTimeMiniCount = 3;  //was 4
int feedTimeMiniCountStart = 3;  //was 4
int feedAmount = 0;

int lastButtonState = HIGH;

boolean triggerFeed = false;
boolean triggerRfid = false;

unsigned long nextFullFeedTime = 0;
unsigned long nextMiniFeedTime = 0;

int cnt = 0;


void setup()
{
  Serial.begin(9600);

  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BUTTON, INPUT);
  Serial.println("CatFeeder v2 2014.03.14");
  Serial.println();
}

void loop()
{
  unsigned long timeNow = millis();

  // if  triggered by button
  // (protoshield is wired to go LOW)
  
  int buttonState = digitalRead(PIN_BUTTON);
  if (buttonState == LOW && lastButtonState != buttonState)
  {
    feed(feedTimeMiniCount);
    if(feedTimeMiniCount > 1){
      feedTimeMiniCount = feedTimeMiniCount - 1;
      Serial.print("feedTimeMiniCount = ");
      Serial.println(feedTimeMiniCount);
    }
    
  }
  lastButtonState = buttonState;

  //Reset the Mini feed amount
  if ((long)(timeNow - nextFullFeedTime) >= 0)
  {
    feedTimeMiniCount = feedTimeMiniCountStart;
    nextFullFeedTime = timeNow + feedIntervalFullMsec;
    blinkAmount(feedTimeMiniCount);
  }
}

void feed(int feedAmount){
  // trigger a feeding (turn servo, light led)
  // since nothing else should run during feeding, delay() is fine
  Serial.println();
  Serial.println("Feeder Trigered");
  Serial.print("feedAmount: ");
  Serial.println(feedAmount);
  digitalWrite(PIN_LED, HIGH);
  feedServo.attach(PIN_SERVO);
  for (cnt = 0; cnt < feedAmount; cnt++)
  {
    Serial.print("Cnt: ");
    Serial.println(cnt);
    feedServo.write(feedRate);
    Serial.println("Forward 1");
    delay(1000);
    feedServo.write(feedReversal);
    Serial.println("Reverse");
    delay(500);
    feedServo.write(feedRate);
    Serial.println("Forward 2");
    delay(500);
    Serial.println("End of For Loop");
  }
  digitalWrite(PIN_LED, LOW);
  feedServo.writeMicroseconds(1500); //Stop servo
  feedServo.detach();
  delay(250);
  //triggerFeed = false;
  blinkAmount(feedAmount-1);  
}

void blinkAmount(int feedAmount){
  for(int i = 5; i > 0; i--){
    for (cnt = 0; cnt < feedAmount; cnt++){
      digitalWrite(PIN_LED, HIGH);
      delay(250);
      digitalWrite(PIN_LED, LOW);
      delay(500);
    }
    delay(1000);
    if(feedAmount < 1){
      Serial.println("feedAmount = 1, Longer Delay");
      for(int j = 24; j > 0; j--){
        digitalWrite(PIN_LED, HIGH);
        delay(125);
        digitalWrite(PIN_LED, LOW);
        delay(125);
      }
    }
  }
}
