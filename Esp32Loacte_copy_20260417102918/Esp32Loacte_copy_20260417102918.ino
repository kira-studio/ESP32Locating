#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

// --- 屏幕硬件配置 ---
#define SCREEN_WIDTH 128  // OLED 宽度（像素）
#define SCREEN_HEIGHT 64  // OLED 高度（像素）
// 初始化 OLED 对象，&Wire 表示使用标准 I2C 接口
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// --- 定位目标配置 ---
// 这里的 MAC 地址必须和你手头的基站设备一致
String MAC_A = "6c:e4:a4:00:c6:a0"; 
String MAC_B = "6c:e4:a4:00:81:a5";

// --- 定位算法变量 ---
float smoothX = 64.0; // 记录当前圆点的 X 坐标（初始在屏幕中间 64 像素处）
int scanTime = 1;     // 每次蓝牙扫描持续的时间（秒）
BLEScan* pBLEScan;    // 声明蓝牙扫描器对象指针

// --- 距离计算函数 (核心数学逻辑) ---
// 利用自由空间损耗公式：距离 = 10^((测量功率 - 信号强度) / (10 * 衰减系数))
float calculateDistance(int rssi) {
  if (rssi == 0) return -1.0; // 如果信号强度为 0，视为无效
  // -60: 在 1 米处测得的 RSSI（参考值）
  // 2.5: 环境衰减因子（室内通常取 2.0 - 3.0，数值越大表示障碍物阻挡越多）
  return pow(10, (float)(-60 - rssi) / (10 * 2.5));
}

void setup() {
  Serial.begin(115200); // 开启电脑调试窗口，波特率 115200

  // 1. 初始化屏幕逻辑
  // 0x3C 是大多数 0.96 寸 OLED 的默认 I2C 地址
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED Init Failed"); // 如果启动失败，在串口窗口报错
    while(1); // 停止执行
  }
  display.clearDisplay(); // 清空屏幕缓冲区
  display.setTextColor(WHITE); // 设置文字颜色为白色
  display.display(); // 将空白内容推送到屏幕

  // 2. 初始化蓝牙扫描环境
  BLEDevice::init("");                 // 初始化 ESP32 蓝牙设备
  pBLEScan = BLEDevice::getScan();      // 获取扫描器
  pBLEScan->setActiveScan(true);        // 设置主动扫描（能获取更多设备信息，但功耗稍高）
  pBLEScan->setInterval(100);           // 设置扫描间隔时间（毫秒）
  pBLEScan->setWindow(99);              // 设置扫描窗口大小（必须小于等于间隔）
}

void loop() {
  // --- A. 扫描逻辑 ---
  // 开始扫描并阻塞等待结果，scanTime 结束后继续运行
  BLEScanResults *foundDevices = pBLEScan->start(scanTime, false);
  float distA = -1, distB = -1; // 默认初始化距离为 -1（表示未找到）

  // 遍历这次扫描到的所有蓝牙设备
  for (int i = 0; i < foundDevices->getCount(); i++) {
    BLEAdvertisedDevice device = foundDevices->getDevice(i);
    String addr = device.getAddress().toString().c_str(); // 获取设备的 MAC 地址

    // 如果地址匹配，根据它的 RSSI（信号强度）算出距离
    if (addr == MAC_A) distA = calculateDistance(device.getRSSI());
    else if (addr == MAC_B) distB = calculateDistance(device.getRSSI());
  }

  // --- B. 绘图逻辑 ---
  display.clearDisplay(); // 每一帧开始都要清空之前的图像
  
  // 1. 绘制顶部 UI 标题和装饰线
  display.setTextSize(1);
  display.setCursor(30, 0);
  display.print("BLE RADAR");
  display.drawFastHLine(0, 10, 128, WHITE); // 在 y=10 的位置画一条横跨全屏的线

  // 2. 绘制基站 A (坐标 15, 35)
  display.drawCircle(15, 35, 3, WHITE); // 画一个小圆圈
  display.setCursor(12, 45);
  display.print("A");

  // 3. 绘制基站 B (坐标 113, 35)
  display.drawCircle(113, 35, 3, WHITE); // 画一个小圆圈
  display.setCursor(110, 45);
  display.print("B");

  // 4. 绘制两基站之间的轨道（视觉引导线）
  display.drawFastHLine(20, 35, 88, WHITE);

  // 5. 计算用户位置并绘制
  if (distA > 0 && distB > 0) {
    // 算法逻辑：ratio = A 距离占总距离的百分比
    // 如果 ratio = 0.5，说明在中间；如果 ratio 越小，说明离 A 越近
    float ratio = distA / (distA + distB); 
    
    // 计算像素坐标：在 15 像素（A 位置）和 113 像素（B 位置）之间滑动
    int targetX = 15 + (int)(ratio * 98);
    targetX = constrain(targetX, 15, 113); // 限制范围，不让小球飞出边界

    // --- 平滑滤波 (关键步骤) ---
    // 下一帧位置 = (上一帧位置 * 0.7) + (本次理论位置 * 0.3)
    // 这样小球在移动时会有“平滑过度”的效果，而不是突兀地乱跳
    smoothX = (smoothX * 0.7) + (targetX * 0.3);

    // 绘制代表“你”的大圆点
    display.fillCircle((int)smoothX, 35, 5, WHITE);
    display.setCursor((int)smoothX - 10, 22);
    display.print("YOU"); // 在圆点上方标注“YOU”

    // 在屏幕底部显示具体数值，方便调试
    display.setCursor(0, 56);
    display.printf("A:%.1fm  B:%.1fm", distA, distB);
  } else {
    // 如果没搜全两个基站，显示搜索提示
    display.setCursor(25, 56);
    display.print("Searching Beacons...");
  }

  display.display(); // 把上面画的所有内容一次性显示到屏幕上

  // --- C. 善后处理 ---
  pBLEScan->clearResults(); // 重要：清空扫描结果，防止 ESP32 内存耗尽死机
  delay(50); // 给一点点休息时间，稳定系统
}