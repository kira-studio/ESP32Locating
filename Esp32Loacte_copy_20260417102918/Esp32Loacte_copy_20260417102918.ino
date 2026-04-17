/**
 * 项目名称：智能蓝牙雷达 & 语音控震系统
 * 适用硬件：ESP32, SSD1306 OLED, 震动马达, 离线语音模块
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

// ================= 引脚与常量配置 =================
#define VIBRATOR_PIN 13       // 震动马达接引脚 13
#define RXD2 16               // 语音模块 TX -> ESP32 RX2 (16)
#define TXD2 17               // 语音模块 RX -> ESP32 TX2 (17)

#define SCREEN_WIDTH 128      // OLED 屏幕宽度
#define SCREEN_HEIGHT 64      // OLED 屏幕高度
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// 【必填】这里改为你手头 Beacon 基站的 MAC 地址
String MAC_A = "6c:e4:a4:00:c6:a0"; 
String MAC_B = "6c:e4:a4:00:81:a5";

// ================= 全局变量 =================
float smoothX = 64.0;         // 小球在屏幕上的位置（平滑处理后的值）
unsigned long vibrateUntil = 0; // 记录震动该停止的时间点（单位：毫秒）
BLEScan* pBLEScan;            // 蓝牙扫描器指针

/**
 * 函数：根据信号强度 (RSSI) 估算距离
 * 公式：d = 10^((Measured Power - RSSI) / (10 * n))
 */
float calculateDistance(int rssi) {
  if (rssi == 0) return -1.0; 
  // -60 是 1 米处的参考信号强度，2.5 是环境衰减系数
  return pow(10, (float)(-60 - rssi) / (10 * 2.5));
}

// ================= 初始化设置 =================
void setup() {
  // 1. 初始化串口：Serial 用于电脑调试，Serial2 用于连接语音模块
  Serial.begin(115200);
  Serial2.begin(9600, SERIAL_8N1, RXD2, TXD2);

  // 2. 初始化硬件引脚
  pinMode(VIBRATOR_PIN, OUTPUT);
  digitalWrite(VIBRATOR_PIN, LOW); // 初始状态关闭马达

  // 3. 初始化 OLED 屏幕
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED 启动失败，请检查连线！");
    while(1); // 启动失败则卡死，方便排查
  }
  display.clearDisplay();
  
  // 4. 初始化蓝牙
  BLEDevice::init("");                 // 初始化蓝牙协议栈
  pBLEScan = BLEDevice::getScan();      // 创建扫描器
  pBLEScan->setActiveScan(true);        // 主动扫描（响应更快）
  pBLEScan->setInterval(100);           // 扫描间隔
  pBLEScan->setWindow(99);              // 扫描窗口大小
}

// ================= 主循环逻辑 =================
void loop() {
  // --- 步骤 1：处理语音模块数据 ---
  if (Serial2.available()) {
    String cmd = Serial2.readStringUntil('\n'); // 读取一行语音模块发来的数据
    cmd.trim(); // 去除多余的空格或换行符
    
    // 如果语音模块识别到你说“震动”，它通过串口发来 "1" 或 "vibrate"
    if (cmd == "vibrate" || cmd == "1") { 
      vibrateUntil = millis() + 1000; // 设定从现在起震动 1 秒（1000ms）
    }
  }

  // --- 步骤 2：马达逻辑 (非阻塞) ---
  // 这里不使用 delay()，而是通过时间戳对比，保证程序运行不卡顿
  if (millis() < vibrateUntil) {
    digitalWrite(VIBRATOR_PIN, HIGH); // 开启震动
  } else {
    digitalWrite(VIBRATOR_PIN, LOW);  // 关闭震动
  }

  // --- 步骤 3：执行蓝牙扫描 ---
  BLEScanResults *foundDevices = pBLEScan->start(1, false); // 扫描 1 秒后返回结果
  float distA = -1, distB = -1;

  for (int i = 0; i < foundDevices->getCount(); i++) {
    BLEAdvertisedDevice device = foundDevices->getDevice(i);
    String addr = device.getAddress().toString().c_str(); // 获取扫描到的设备地址
    
    // 如果匹配到 Beacon A 或 B，计算其距离
    if (addr == MAC_A) distA = calculateDistance(device.getRSSI());
    else if (addr == MAC_B) distB = calculateDistance(device.getRSSI());
  }

  // --- 步骤 4：OLED 绘图显示 ---
  display.clearDisplay(); // 刷新画布
  
  // A. 顶部状态栏逻辑
  if (millis() < vibrateUntil) {
    display.fillRoundRect(0, 0, 128, 12, 3, WHITE); // 画白色背景
    display.setTextColor(BLACK);                   // 黑字
    display.setCursor(10, 2);
    display.print("VOICE COMMAND ACTIVE");         // 显示语音指令生效中
  } else {
    display.setTextColor(WHITE);                   // 白字
    display.setCursor(30, 2);
    display.print("BLE RADAR SCAN");               // 普通扫描模式
  }

  // B. 绘制雷达比例尺
  display.drawCircle(15, 35, 3, WHITE);   // 左边圆圈：代表基站 A
  display.drawCircle(113, 35, 3, WHITE);  // 右边圆圈：代表基站 B
  display.drawFastHLine(20, 35, 88, WHITE); // 中间的连线

  // C. 计算并绘制小球位置
  if (distA > 0 && distB > 0) {
    // 计算 A 在总距离中的占比
    float ratio = distA / (distA + distB); 
    // 映射到屏幕坐标（15 到 113 像素之间）
    int targetX = 15 + (int)(ratio * 98);
    
    // 平滑处理公式：为了防止小球因为信号波动乱闪，采用 70% 旧位置 + 30% 新位置
    smoothX = (smoothX * 0.7) + (constrain(targetX, 15, 113) * 0.3);
    display.fillCircle((int)smoothX, 35, 5, WHITE); // 画实心球代表你自己
    
    display.setCursor(0, 56);
    display.printf("A:%.1fm B:%.1fm", distA, distB); // 底部显示精确数值
  } else {
    display.setCursor(25, 56);
    display.print("Searching Beacons..."); // 未搜到时显示
  }

  display.display();        // 将以上绘图内容推送到屏幕显示
  pBLEScan->clearResults(); // 必须清除结果，否则内存会溢出导致死机
}