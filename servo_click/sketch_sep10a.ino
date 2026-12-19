#include <WiFi.h>
#include <Servo.h> 
//#include <WebServer.h>

#include <WiFiClientSecure.h>


#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include "esp_camera.h"

String serverName = "noroboone.tavridarobotics.online";   //REPLACE WITH YOUR DOMAIN NAME

String serverPath = "/stest/up.php";     // The default serverPath should be upload.php

const int serverPort = 443; //server port for HTTPS

String botid;

WiFiClientSecure client;

// CAMERA_MODEL_AI_THINKER
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27

#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

const int timerInterval = 30000;    // time between each HTTP POST image
unsigned long previousMillis = 0;   // last time image was sent

const char* ssid     = "trobots";
const char* password = "11571157";


Servo servo1,servo2,servo3;

int sendfoto=0;




void setup() {

  Serial.begin(115200);
 //pinMode(14, OUTPUT);

 //pinMode(14, OUTPUT);
/*
 ESP32PWM::allocateTimer(0);
  ESP32PWM::allocateTimer(1);
  ESP32PWM::allocateTimer(2);*/

  int minAngle=0;
  int maxAngle=180;

  //servo1.setPeriodHertz(50);
  servo1.attach(12, Servo::CHANNEL_NOT_ATTACHED, minAngle, maxAngle);
 

  //servo2.setPeriodHertz(50);
  servo2.attach(13, Servo::CHANNEL_NOT_ATTACHED, minAngle, maxAngle);

  pinMode(2, OUTPUT);
  digitalWrite(2, LOW);

  //servo3.setPeriodHertz(50);
  servo3.attach(2, Servo::CHANNEL_NOT_ATTACHED, minAngle, maxAngle);



  //servo3.write(0);



   //WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); 
  
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;// PIXFORMAT_GRAYSCALE;

  // init with high specs to pre-allocate larger buffers
  config.grab_mode = CAMERA_GRAB_LATEST;
  if(psramFound()){
    Serial.printf("PSRAM %d\n",ESP.getPsramSize());
    config.frame_size = FRAMESIZE_XGA;
    config.jpeg_quality = 10;  //0-63 lower number means higher quality
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    Serial.println("NO PSRAM");
 
    config.frame_size = FRAMESIZE_VGA;
    config.jpeg_quality = 10;  //0-63 lower number means higher quality
    config.fb_count = 1;
    config.fb_location=CAMERA_FB_IN_DRAM;
  }
  
  // camera init
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x\n", err);
    delay(1000);
    ESP.restart();
  }




    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED) {
        delay(1000);
        Serial.println("Connecting to Wi-Fi..");
    }
    botid = WiFi.macAddress();
    Serial.println("Connected to the Wi-Fi network");
    Serial.println("Bot id: "+botid);
    sendPhoto();


  
}

void loop() {


  delay(500); 

  String cmd_raw="";

  if ((WiFi.status() == WL_CONNECTED)) {
    Serial.println("IP-address: ");
    Serial.println(WiFi.localIP());

    //sendPhoto();
    String cmd_raw=getCmd();
    cmd_raw.trim();
    char buf[1000];
    cmd_raw.toCharArray(buf,1000,0);   
    
    if(strlen(buf)>0)
    {


      //Serial.println("cmd_raw:'"+String(buf)+"'"); 
      
      char *pch = strtok(buf, "\n"); 
      
      while (pch != NULL) 
      {
         String cmd((pch));
         cmd.trim();
         
        Serial.println("--------");
        Serial.print(cmd);
        Serial.println("\n--------");

        String name=cmd.substring(0,cmd.indexOf('='));
        String value=cmd.substring(cmd.indexOf('=')+1);

        if(name.equals("sendfoto"))
        {
          sendfoto=value.toInt();
        }
        if(name.equals("delay"))
        {
          delay(value.toInt());
        }
        if(name.equals("servo1"))
        {
          servo1.write(value.toInt());
          
         
        }
        if(name.equals("servo2"))
        {
          servo2.write(value.toInt());
         
        }
        if(name.equals("servo3"))
        {
          servo3.write(value.toInt());

         
        }  
        
        Serial.println("name="+name+" val="+value);


        pch = strtok(NULL, "\n");
      }

    }
    else
    {
      Serial.println ("no commanad");  
    }

    if(sendfoto || 1)
    {
      sendPhoto();
    }
  }
  else
  {
    Serial.println("No wifi");
  }


  
}


String getCmd()
{
  String getAll;
  String getBody;
  
  client.setInsecure();

  Serial.println("Connecting to server: " + serverName);
  if (client.connect(serverName.c_str(), serverPort)) {
    Serial.println("Connection successful!"); 

    client.println("GET " + serverPath + "?id="+botid+" HTTP/1.1");
    client.println("Host: " + serverName);

    client.println();   


    
    int timoutTimer = 10000;
    long startTimer = millis();
    boolean state = false;
    
    while ((startTimer + timoutTimer) > millis()) {

      delay(100);      
      while (client.available()) {
        char c = client.read();
        if (c == '\n') {
          if (getAll.length()==0) { state=true; }
          getAll = "";
        }
        else if (c != '\r') { getAll += String(c); }
        if (state==true) { getBody += String(c); }
        startTimer = millis();
      }
      if (getBody.length()>0) { break; }
    }
    Serial.println();
    client.stop();
    Serial.println(getBody);
  }
  else {
    getBody = "";
    Serial.println("connect error "+getBody);
  }
   



  return getBody;  
}

String sendPhoto() {
  String getAll;
  String getBody;

  camera_fb_t * fb = NULL;
  fb = esp_camera_fb_get();
  if(!fb) {
    Serial.println("Camera capture failed");
    delay(1000);
    ESP.restart();
  }
  
  Serial.println("Connecting to server: " + serverName);
  
  client.setInsecure(); 
  if (client.connect(serverName.c_str(), serverPort)) {
    Serial.println("Connection successful!");    
    String head = "--RandomNerdTutorials\r\nContent-Disposition: form-data; name=\"imageFile\"; filename=\"esp32-cam.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n";
    String tail = "\r\n--RandomNerdTutorials--\r\n";

    uint32_t imageLen = fb->len;
    uint32_t extraLen = head.length() + tail.length();
    uint32_t totalLen = imageLen + extraLen;
  
    client.println("POST " + serverPath + "?id="+botid+" HTTP/1.1");
    client.println("Host: " + serverName);
    client.println("Content-Length: " + String(totalLen));
    client.println("Content-Type: multipart/form-data; boundary=RandomNerdTutorials");
    client.println();
    client.print(head);
  
    uint8_t *fbBuf = fb->buf;
    size_t fbLen = fb->len;
    for (size_t n=0; n<fbLen; n=n+1024) {
      if (n+1024 < fbLen) {
        client.write(fbBuf, 1024);
        fbBuf += 1024;
      }
      else if (fbLen%1024>0) {
        size_t remainder = fbLen%1024;
        client.write(fbBuf, remainder);
      }
    }   
    client.print(tail);
    
    esp_camera_fb_return(fb);
    
    int timoutTimer = 10000;
    long startTimer = millis();
    boolean state = false;
    
    while ((startTimer + timoutTimer) > millis()) {
      Serial.print(".");
      delay(100);      
      while (client.available()) {
        char c = client.read();
        if (c == '\n') {
          if (getAll.length()==0) { state=true; }
          getAll = "";
        }
        else if (c != '\r') { getAll += String(c); }
        if (state==true) { getBody += String(c); }
        startTimer = millis();
      }
      if (getBody.length()>0) { break; }
    }
    Serial.println();
    client.stop();
    Serial.println(getBody);
  }
  else {
    getBody = "Connection to " + serverName +  " failed.";
    Serial.println(getBody);
  }
  return getBody;
}
