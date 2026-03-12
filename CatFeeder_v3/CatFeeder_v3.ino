// Cat food feeder
// based on some code from a guy on the internet
// v2, 3/14/14
// v3, 4/5/25
// v4, 2/18/26
// v5, 3/11/26

#include <Servo.h>

#define PIN_SERVO 9
#define PIN_BUTTON 2
#define PIN_LED 6

Servo feedServo;

unsigned long feedIntervalFullMsec = 28800000;  //28800000; // 8 hours
unsigned long feedIntervalMiniMsec = 1800000;   // 1/2 hour

const int forwardFeedRate = 80;
const int reverseFeedRate = 107;
const int offRate = 90;
const int stepDelay = 10;

const int forwardFeedTime1 = 1500;
const int reverseFeedTime = 750;
const int forwardFeedTime2 = 750;

const int feedTimeMiniCountStart = 10;
int feedTimeMiniCount = 10;
int feedAmount = 0;

int lastButtonState = HIGH;

boolean triggerFeed = false;
boolean triggerRfid = false;

unsigned long nextFullFeedTime = 0;
unsigned long nextMiniFeedTime = 0;

int cnt = 0;


void setup() {
  Serial.begin(9600);

  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BUTTON, INPUT);
  Serial.println("CatFeeder v5 2026.3.11");
  Serial.println();
}

void loop() {
  unsigned long timeNow = millis();

  // if triggered by button
  // (protoshield is wired to go LOW)

  int buttonState = digitalRead(PIN_BUTTON);
  if (buttonState == LOW && lastButtonState != buttonState) {
    feed(feedTimeMiniCount);
    if (feedTimeMiniCount > 1) {
      feedTimeMiniCount = feedTimeMiniCount - 1;
      Serial.print("feedTimeMiniCount = ");
      Serial.println(feedTimeMiniCount);
    }
  }
  lastButtonState = buttonState;

  //Reset the Mini feed amount
  if ((long)(timeNow - nextFullFeedTime) >= 0) {
    feedTimeMiniCount = feedTimeMiniCountStart;
    feed(feedTimeMiniCount);
    nextFullFeedTime = timeNow + feedIntervalFullMsec;
  }
}

void feed(int feedAmount) {
  // trigger a feeding (turn servo, light led)
  // since nothing else should run during feeding, delay() is fine
  Serial.println();
  Serial.println("Feeder Trigered");
  Serial.print("feedAmount: ");
  Serial.println(feedAmount);
  digitalWrite(PIN_LED, HIGH);
  feedServo.attach(PIN_SERVO);
  for (cnt = 0; cnt < feedAmount; cnt++) {
    Serial.print("Cnt: ");
    Serial.println(cnt);
    
    Serial.println("Forward 1");
    forward(forwardFeedTime1, stepDelay);
    
    Serial.println("Reverse");
    reverse(reverseFeedTime, stepDelay);
    
    Serial.println("Forward 2");
    forward(forwardFeedTime2, stepDelay);
  }
  digitalWrite(PIN_LED, LOW);
  feedServo.writeMicroseconds(1500);  //Stop servo
  feedServo.detach();
  delay(250);
  blinkAmount(feedAmount - 1);
}

void blinkAmount(int feedAmount) {
  for (int i = 5; i > 0; i--) {
    for (cnt = 0; cnt < feedAmount; cnt++) {
      digitalWrite(PIN_LED, HIGH);
      delay(250);
      digitalWrite(PIN_LED, LOW);
      delay(500);
    }
    delay(1000);
    if (feedAmount < 1) {
      Serial.println("feedAmount = 1, Longer Delay");
      for (int j = 24; j > 0; j--) {
        digitalWrite(PIN_LED, HIGH);
        delay(125);
        digitalWrite(PIN_LED, LOW);
        delay(125);
      }
    }
  }
}

void forward(int driveTimeMicroseconds, int stepDelay) {
  drive(driveTimeMicroseconds, stepDelay, forwardFeedRate);
}

void reverse(int driveTimeMicroseconds, int stepDelay) {
  drive(driveTimeMicroseconds, stepDelay, reverseFeedRate);
}

void drive(int driveTimeMicroseconds, int stepDelay, int feedRate) {
  int driveDelay = getDriveTime(feedRate, stepDelay, driveTimeMicroseconds);

  startDrive(feedRate, stepDelay);
  delay(driveDelay);
  stopDrive(feedRate, stepDelay);
}

void startDrive(int maxRate, int stepDelay) {
  // if maxRate is greater than 90, increase to that
  if (maxRate > offRate){
    for (int i = offRate; i < maxRate; i += 1) {
      feedServo.write(i);
      delay(stepDelay);
    }
  } else {
    for (int i = offRate; i > maxRate; i += -1) {
      feedServo.write(i);
      delay(stepDelay);
    }
  }
}

void stopDrive(int maxRate, int stepDelay) {
  // if maxRate is greater than offRate, decrease from that to 90 
  if (maxRate > offRate){
    for (int i = maxRate; i > offRate; i += -1) {
      feedServo.write(i);
      delay(stepDelay);
    }
  } else {
    for (int i = maxRate; i < offRate; i += 1) {
      feedServo.write(i);
      delay(stepDelay);
    }
  }
}

int getDriveTime(int maxRate, int stepDelay, int driveTimeMicroseconds) {
  int steps = abs(offRate - maxRate);
  int rampTime = steps * stepDelay;
  int delayTime = driveTimeMicroseconds - 2 * (rampTime);
  if (delayTime > 0) {
    return delayTime;
  }

  Serial.print("DriveTime calculated to be less than 0: ");
  Serial.println(delayTime);
  return 0;
}
