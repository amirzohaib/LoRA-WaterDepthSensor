#include <Arduino.h>
#include <TFT_eSPI.h>

#include <stdlib.h>
#include <string.h>

#ifndef CYD_UART_RX_PIN
#define CYD_UART_RX_PIN 27
#endif

#ifndef DEPTH_RANGE_MM
#define DEPTH_RANGE_MM 10000UL
#endif

#ifndef STALE_AFTER_MS
#define STALE_AFTER_MS 6000UL
#endif

static_assert(DEPTH_RANGE_MM > 0, "DEPTH_RANGE_MM must be greater than zero");

namespace
{
constexpr uint32_t SERIAL_BAUD = 9600;
constexpr uint32_t DEBUG_BAUD = 115200;
constexpr uint8_t UART_RX_BUFFER_SIZE = 48;
constexpr int16_t GAUGE_X = 30;
constexpr int16_t GAUGE_Y = 155;
constexpr int16_t GAUGE_WIDTH = 260;
constexpr int16_t GAUGE_HEIGHT = 28;
constexpr uint8_t BACKLIGHT_PIN = 21;

constexpr uint16_t COLOR_BACKGROUND = TFT_BLACK;
constexpr uint16_t COLOR_PANEL = 0x18E3;
constexpr uint16_t COLOR_TEXT = TFT_WHITE;
constexpr uint16_t COLOR_MUTED = 0x9CF3;
constexpr uint16_t COLOR_ACCENT = 0x05BF;
constexpr uint16_t COLOR_GOOD = 0x07E0;
constexpr uint16_t COLOR_WARNING = 0xFD20;
constexpr uint16_t COLOR_BAD = 0xF800;

TFT_eSPI display;
HardwareSerial depthSerial(2);
char lineBuffer[UART_RX_BUFFER_SIZE];
size_t lineLength = 0;
bool lineOverflow = false;
bool hasDepth = false;
bool staleState = true;
uint32_t lastDepthMm = 0;
uint32_t lastPacketMs = 0;

bool parseDepthLine(const char *line, size_t length, uint32_t *depthMm)
{
  static const char prefix[] = "DEPTH_MM=";
  constexpr size_t prefixLength = sizeof(prefix) - 1;

  if (length <= prefixLength
      || memcmp(line, prefix, prefixLength) != 0)
  {
    return false;
  }

  uint32_t parsed = 0;
  for (size_t index = prefixLength; index < length; ++index)
  {
    const char character = line[index];
    if (character < '0' || character > '9')
    {
      return false;
    }

    const uint32_t digit = static_cast<uint32_t>(character - '0');
    if (digit > DEPTH_RANGE_MM
        || parsed > (DEPTH_RANGE_MM - digit) / 10UL)
    {
      return false;
    }
    parsed = parsed * 10UL + digit;
  }

  if (parsed > DEPTH_RANGE_MM)
  {
    return false;
  }

  *depthMm = parsed;
  return true;
}

void drawStaticLayout()
{
  display.fillScreen(COLOR_BACKGROUND);
  display.fillRoundRect(8, 8, 304, 34, 7, COLOR_PANEL);
  display.setTextDatum(MC_DATUM);
  display.setTextColor(COLOR_TEXT, COLOR_PANEL);
  display.drawString("WATER TANK", 160, 25, 4);

  display.setTextColor(COLOR_MUTED, COLOR_BACKGROUND);
  display.drawCentreString("DEPTH", 160, 48, 2);
  display.drawCentreString("0 m", GAUGE_X, 192, 2);
  display.drawCentreString("10 m", GAUGE_X + GAUGE_WIDTH, 192, 2);
  display.drawRoundRect(GAUGE_X, GAUGE_Y, GAUGE_WIDTH, GAUGE_HEIGHT,
                        7, COLOR_MUTED);

  display.fillRoundRect(8, 214, 304, 20, 6, COLOR_PANEL);
}

void drawDepth(uint32_t depthMm)
{
  char depthText[20];
  const uint32_t metres = depthMm / 1000UL;
  const uint32_t centimetres = (depthMm % 1000UL) / 10UL;
  snprintf(depthText, sizeof(depthText), "%lu.%02lu m",
           static_cast<unsigned long>(metres),
           static_cast<unsigned long>(centimetres));

  display.fillRect(25, 72, 270, 46, COLOR_BACKGROUND);
  display.setTextDatum(MC_DATUM);
  display.setTextColor(COLOR_TEXT, COLOR_BACKGROUND);
  display.drawCentreString(depthText, 160, 72, 4);

  display.fillRect(50, 121, 220, 22, COLOR_BACKGROUND);
  display.setTextColor(COLOR_MUTED, COLOR_BACKGROUND);
  snprintf(depthText, sizeof(depthText), "%lu mm",
           static_cast<unsigned long>(depthMm));
  display.drawCentreString(depthText, 160, 122, 2);

  const int16_t innerWidth = GAUGE_WIDTH - 4;
  const int16_t fillWidth = static_cast<int16_t>(
      (static_cast<uint64_t>(depthMm) * innerWidth) / DEPTH_RANGE_MM);
  display.fillRoundRect(GAUGE_X + 2, GAUGE_Y + 2, innerWidth,
                        GAUGE_HEIGHT - 4, 5, COLOR_PANEL);
  if (fillWidth > 0)
  {
    display.fillRoundRect(GAUGE_X + 2, GAUGE_Y + 2, fillWidth,
                          GAUGE_HEIGHT - 4, 5,
                          depthMm >= DEPTH_RANGE_MM
                              ? COLOR_WARNING : COLOR_ACCENT);
  }
}

void drawConnectionState(bool stale)
{
  const uint16_t color = stale ? COLOR_BAD : COLOR_GOOD;
  const char *label = stale ? "NO DATA - CHECK LR30" : "LIVE";
  display.fillRoundRect(8, 214, 304, 20, 6, COLOR_PANEL);
  display.fillCircle(23, 224, 4, color);
  display.setTextDatum(ML_DATUM);
  display.setTextColor(stale ? COLOR_WARNING : COLOR_GOOD, COLOR_PANEL);
  display.drawString(label, 34, 224, 2);
}

void renderReading()
{
  if (hasDepth)
  {
    drawDepth(lastDepthMm);
  }

  staleState = !hasDepth
            || static_cast<uint32_t>(millis() - lastPacketMs) > STALE_AFTER_MS;
  drawConnectionState(staleState);
}

void acceptLine()
{
  if (lineOverflow)
  {
    Serial.println("Rejected oversized LR30 serial line");
  }
  else
  {
    uint32_t depthMm = 0;
    if (parseDepthLine(lineBuffer, lineLength, &depthMm))
    {
      lastDepthMm = depthMm;
      lastPacketMs = millis();
      hasDepth = true;
      Serial.printf("Depth received: %lu mm\n",
                    static_cast<unsigned long>(depthMm));
      renderReading();
    }
  }

  lineLength = 0;
  lineOverflow = false;
}

void pollDepthSerial()
{
  while (depthSerial.available() > 0)
  {
    const char character = static_cast<char>(depthSerial.read());

    if (character == '\n')
    {
      if (lineLength > 0 && lineBuffer[lineLength - 1] == '\r')
      {
        --lineLength;
      }
      acceptLine();
      continue;
    }

    if (!lineOverflow)
    {
      if (lineLength < sizeof(lineBuffer) - 1)
      {
        lineBuffer[lineLength++] = character;
      }
      else
      {
        lineOverflow = true;
      }
    }
  }
}
}

void setup()
{
  Serial.begin(DEBUG_BAUD);
  depthSerial.begin(SERIAL_BAUD, SERIAL_8N1, CYD_UART_RX_PIN, -1);

  pinMode(BACKLIGHT_PIN, OUTPUT);
  digitalWrite(BACKLIGHT_PIN, HIGH);

  display.init();
  display.setRotation(1);
  display.setTextWrap(false);
  drawStaticLayout();
  renderReading();

  Serial.printf("CYD depth display ready; UART RX=GPIO%d at %lu baud\n",
                CYD_UART_RX_PIN,
                static_cast<unsigned long>(SERIAL_BAUD));
}

void loop()
{
  pollDepthSerial();

  const bool nowStale = !hasDepth
                     || static_cast<uint32_t>(millis() - lastPacketMs)
                        > STALE_AFTER_MS;
  if (nowStale != staleState)
  {
    staleState = nowStale;
    drawConnectionState(staleState);
  }

  delay(2);
}
