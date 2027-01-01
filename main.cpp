#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_GC9A01A.h>
#include <math.h>
#include <Wire.h>

// Piny pro XIAO ESP32-S3 + Waveshare 1.28" (GC9A01A)
#define TFT_CS    44
#define TFT_DC    43
#define TFT_MOSI   9
#define TFT_SCLK   7
#define TFT_RST    4
#define TFT_BL     3





//gyroskop


#define I2C_SDA 5
#define I2C_SCL 6
#define MPU_ADDR 0x68



float accX = 0, accY = 0, accZ = 1.0f;
float prevAccX = 0, prevAccY = 0, prevAccZ = 1.0f;
bool prvniCteniIMU = true;
float gyroX = 0, gyroY = 0;
float gyroCilX = 0, gyroCilY = 0;
unsigned long posledniCteniIMU = 0;
const int intervalIMU = 30; // cca 33 Hz
bool mpuPripojeno = false;

// Barvy kompatibilni s puvodnim TFT_eSPI kodem
#define TFT_BLACK    GC9A01A_BLACK
#define TFT_CYAN     GC9A01A_CYAN
#define TFT_RED      GC9A01A_RED
#define TFT_ORANGE   GC9A01A_ORANGE
#define TFT_YELLOW   GC9A01A_YELLOW
#define TFT_GREEN    GC9A01A_GREEN
#define TFT_MAGENTA  GC9A01A_MAGENTA
#define TFT_DARKGREY GC9A01A_DARKGREY

// Hardwarove SPI
Adafruit_GC9A01A tft(TFT_CS, TFT_DC, TFT_RST);

int x = 120, y = 120;
int r = 24;  // zakulacení (zvětšené oči)
int sprSize = (r * 2) + 30;

// rozměry společného spritu pro celý obličej (oči + pusa)
int oblicejW = 140;
int oblicejH = 140;
int stredOciX = oblicejW / 2;
int stredOciY = 38;
int vyskaJenOci = stredOciY + r + 8;  // když není vidět pusa, pošleme jen horní část

GFXcanvas16 spr(oblicejW, oblicejH);  // jeden společný sprite pro obě oči i pusu

float AktualniHVicko = 0;
int cilHVicko = 0;
float fade = 0.0;
float cilFade = 0.0;

float aktualMrknutiOka = 0.0;
float cilMrknutiOka = 0.0;

float aktualSrdce = 0.0;
float cilSrdce = 0.0;

float aktualR = r;
int cilR = r;
float aktualX = 0;
float aktualY = 0;
int cilX = 0;
int cilY = 0;
unsigned long casZ = 0;
unsigned long IntervalEmoce = 6000;

unsigned long posledniS = 0;
const int intervalS = 20;
unsigned long casEmoce = 0;

int pusaw = 60;
int pusah = 90;

float aktualSpodniVicko = 55;
int cilSpodniVicko = 55;

unsigned long intervalPohledu = 3000;
unsigned long casMrknuti = 0;
unsigned long intervalMrknuti = 3000;
bool mrka = false;
bool mrkaZavira = false;

// probuzení po HELLO: oči se otevřou a dvakrát zamrkají
bool probouziSe = true;
int zbyvaMrknutiProbuzeni = 2;
unsigned long casDalsihoMrknuti = 0;

float aktualMrknuti = 0;
int cilMrknuti = 0;

// minulá pozice obličeje (abychom mazali jen to, co po něm zbylo)
bool maPredchoziSnimek = false;
int staryX = 0, staryY = 0, staryW = 0, staryH = 0;

enum Emoce {
  NORMAL,
  RADOST,
  VZTEK,
  PREKVAPENI,
  OSPALOST,
  ZABAVA,
  ZATRESENI,
  SPANEK,
  SMUTEK,
  STRACH,
  ZAMILOVANY,
  MRKNUTI,
};

Emoce seznamEmoci[] = {NORMAL, RADOST, VZTEK, PREKVAPENI, OSPALOST, ZABAVA, SMUTEK, STRACH, MRKNUTI, ZAMILOVANY};
int pocetEmoci = 10;

Emoce aktualniEmoce = NORMAL;

// náhrada za spr.fillEllipse() (Adafruit_GFX nemá vestavěné fillEllipse)
void vyplnElipsu(int cx, int cy, int rx, int ry, uint16_t barva) {
  if (rx <= 0 || ry <= 0) return;

  for (int dy = -ry; dy <= ry; dy++) {
    float pomer = (float)dy / (float)ry;
    float vnitrni = 1.0f - (pomer * pomer);
    if (vnitrni < 0.0f) continue;

    int polSirka = (int)roundf(rx * sqrtf(vnitrni));
    spr.drawFastHLine(cx - polSirka, cy + dy, polSirka * 2 + 1, barva);
  }
}

// rychlé odeslání spritu přes SPI (jen potřebnou výšku)
void posliSprite(int dx, int dy, int w, int h) {
  if (dx >= 0 && dy >= 0 && dx + w <= tft.width() && dy + h <= tft.height()) {
    tft.startWrite();
    tft.setAddrWindow(dx, dy, w, h);
    tft.writePixels(spr.getBuffer(), (uint32_t)w * h);
    tft.endWrite();
  } else {
    tft.drawRGBBitmap(dx, dy, spr.getBuffer(), w, h);
  }
}

// smaže jen úzké pruhy po minulém snímku, které nepřekryl nový snímek
void smazZbytek(int ox, int oy, int ow, int oh, int nx, int ny, int nw, int nh) {
  if (ox + ow <= nx || nx + nw <= ox || oy + oh <= ny || ny + nh <= oy) {
    tft.fillRect(ox, oy, ow, oh, TFT_BLACK);
    return;
  }

  if (oy < ny) {
    tft.fillRect(ox, oy, ow, ny - oy, TFT_BLACK);
  }
  if (oy + oh > ny + nh) {
    tft.fillRect(ox, ny + nh, ow, (oy + oh) - (ny + nh), TFT_BLACK);
  }

  int y1 = max(oy, ny);
  int y2 = min(oy + oh, ny + nh);
  int spolecnaVyska = y2 - y1;

  if (spolecnaVyska > 0) {
    if (ox < nx) {
      tft.fillRect(ox, y1, nx - ox, spolecnaVyska, TFT_BLACK);
    }
    if (ox + ow > nx + nw) {
      tft.fillRect(nx + nw, y1, (ox + ow) - (nx + nw), spolecnaVyska, TFT_BLACK);
    }
  }
}

void startupScreen() {
  tft.fillScreen(TFT_BLACK);

  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setTextSize(4);

  // Vycentrování znaku jako MC_DATUM (znak při size 4 má viditelný rozměr 20x28 px)
  const char text[] = "HELLO";
  const int poziceX[] = {x - 48, x - 24, x, x + 24, x + 48};

  for (int i = 0; i < 5; i++) {
    tft.setCursor(poziceX[i] - 10, y - 14);
    tft.print(text[i]);
    delay(500);
  }

  tft.fillScreen(TFT_BLACK);
}

// inicializace MPU6050 po I2C (bez externích knihoven)
void initIMU() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000);

  // Probuzení MPU6050 (PWR_MGMT_1 = 0x6B -> 0x00)
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) {
    mpuPripojeno = false;
    Serial.println("MPU6050 nenalezeno na I2C");
    return;
  }

  // Rozsah akcelerometru +-4g (ACCEL_CONFIG = 0x1C -> 0x08)
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x1C);
  Wire.write(0x08);
  Wire.endTransmission();

  mpuPripojeno = true;
  prvniCteniIMU = true;
  Serial.println("MPU6050 pripojeno");
}

// čtení akcelerometru a převod otřesu na pohyb očí
void cteniIMU(unsigned long ted) {
  if (!mpuPripojeno || ted - posledniCteniIMU < intervalIMU) return;
  posledniCteniIMU = ted;

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);  // ACCEL_XOUT_H
  if (Wire.endTransmission(false) != 0) return;

  if (Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)6, (uint8_t)true) != 6) return;

  int16_t rawX = (Wire.read() << 8) | Wire.read();
  int16_t rawY = (Wire.read() << 8) | Wire.read();
  int16_t rawZ = (Wire.read() << 8) | Wire.read();

  // Převod na g (pro rozsah +-4g je citlivost 8192 LSB/g)
  accX = rawX / 8192.0f;
  accY = rawY / 8192.0f;
  accZ = rawZ / 8192.0f;

  if (prvniCteniIMU) {
    prevAccX = accX;
    prevAccY = accY;
    prevAccZ = accZ;
    prvniCteniIMU = false;
    return;
  }

  float dX = accX - prevAccX;
  float dY = accY - prevAccY;
  float dZ = accZ - prevAccZ;
  prevAccX = accX;
  prevAccY = accY;
  prevAccZ = accZ;

  float silaOtresu = sqrtf(dX * dX + dY * dY + dZ * dZ);
  if (silaOtresu > 0.15f) {
    // Oči zapruží podle směru třesení (pásmo necitlivosti 0.15g filtruje šum)
    gyroCilX = constrain(gyroCilX + dX * 14.0f, -24.0f, 24.0f);
    gyroCilY = constrain(gyroCilY + dY * 14.0f, -24.0f, 24.0f);
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, LOW);

  // Hardwarové SPI pro XIAO ESP32-S3
  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);

  // Inicializace GC9A01A na 40 MHz
  tft.begin(40000000);
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);

  x = tft.width() / 2;
  y = tft.height() / 2;

  randomSeed(esp_random());
  IntervalEmoce = random(5000, 10001);

  if (spr.getBuffer() == nullptr) {
    Serial.println("Chyba alokace spritu!");
    while (true) {
      delay(1000);
    }
  }

  // Zapnout podsvícení až po vymazání displeje (bez bliknutí)
  digitalWrite(TFT_BL, HIGH);

  initIMU();

  startupScreen();

  // Časovače spustit až po startupScreen(), ať první emoce neuteče hned
  unsigned long ted = millis();
  casZ = ted;
  casEmoce = ted;
  casMrknuti = ted;
  posledniS = ted;

  // Probuzení: oči začnou zavřené a plynule se otevřou, pak 2x zamrkají
  probouziSe = true;
  zbyvaMrknutiProbuzeni = 2;
  aktualMrknuti = sprSize;
  cilMrknuti = 0;
  mrka = false;
  mrkaZavira = false;
  casDalsihoMrknuti = 0;
}

bool jePusaVidet(unsigned long ted) {
  if (aktualniEmoce == RADOST) return true;
  if (aktualniEmoce == MRKNUTI) return true;
  if (aktualniEmoce == ZABAVA && ted - casEmoce >= 3100) return true;
  if (aktualniEmoce == ZAMILOVANY) return true;
  return false;
}

void pusa(int cx, int cy, unsigned long ted) {
  if (aktualniEmoce == RADOST) {
    spr.fillCircle(cx, cy - 30, 18, TFT_CYAN);
    spr.fillCircle(cx, cy - 36, 18, TFT_BLACK);
  }

  else if (aktualniEmoce == MRKNUTI) {
    spr.fillCircle(cx, cy - 30, 15, TFT_CYAN);
    spr.fillRect(cx - 16, cy - 46, 36, 16, TFT_BLACK);
  }

  else if (aktualniEmoce == ZAMILOVANY) {
    uint16_t barvaPusy = tft.color565(255, 60, 120);
    spr.fillCircle(cx, cy - 30, 16, barvaPusy);
    spr.fillCircle(cx, cy - 35, 16, TFT_BLACK);
  }

  else if (aktualniEmoce == ZABAVA) {
    unsigned long casZabavy = ted - casEmoce;

    if (casZabavy >= 3100) {
      uint16_t duha[] = {TFT_RED, TFT_ORANGE, TFT_YELLOW, TFT_GREEN, TFT_CYAN, TFT_MAGENTA};
      int pocetBarev = 6;
      int sirkaPruhu = 4;
      int startX = cx - (pocetBarev * sirkaPruhu) / 2;

      int delkaProudu = min((int)((casZabavy - 3100) / 10), 45);
      int vlna = (ted / 80) % 4;

      // Otevřená pusinka ("bleee")
      vyplnElipsu(cx, cy - 22, 12, 6, TFT_CYAN);

      // Duhové pruhy (hlídáme, ať výška pruhu není záporná)
      for (int i = 0; i < pocetBarev; i++) {
        int px = startX + i * sirkaPruhu;
        int posunY = (i % 2 == 0) ? vlna : -vlna;
        int vyskaPruhu = delkaProudu + posunY;
        if (vyskaPruhu > 0) {
          spr.fillRect(px, cy - 20, sirkaPruhu, vyskaPruhu, duha[i]);
        }
      }
    }
  }
}

void Hvezdicka(int stredX, int stredY, int Vel, float uhel, uint16_t barva) {
  int tloustka = Vel / 2;

  float cos1 = cosf(uhel);
  float sin1 = sinf(uhel);
  float cos2 = cosf(uhel + PI / 2.0f);
  float sin2 = sinf(uhel + PI / 2.0f);

  int x1 = stredX + (int)(cos1 * Vel);
  int y1 = stredY + (int)(sin1 * Vel);
  int x2 = stredX - (int)(cos1 * Vel);
  int y2 = stredY - (int)(sin1 * Vel);

  int bx1 = stredX + (int)(cos2 * tloustka);
  int by1 = stredY + (int)(sin2 * tloustka);
  int bx2 = stredX - (int)(cos2 * tloustka);
  int by2 = stredY - (int)(sin2 * tloustka);

  spr.fillTriangle(x1, y1, bx1, by1, bx2, by2, barva);
  spr.fillTriangle(x2, y2, bx1, by1, bx2, by2, barva);

  int x3 = stredX + (int)(cos2 * Vel);
  int y3 = stredY + (int)(sin2 * Vel);
  int x4 = stredX - (int)(cos2 * Vel);
  int y4 = stredY - (int)(sin2 * Vel);

  int bx3 = stredX + (int)(cos1 * tloustka);
  int by3 = stredY + (int)(sin1 * tloustka);
  int bx4 = stredX - (int)(cos1 * tloustka);
  int by4 = stredY - (int)(sin1 * tloustka);

  spr.fillTriangle(x3, y3, bx3, by3, bx4, by4, barva);
  spr.fillTriangle(x4, y4, bx3, by3, bx4, by4, barva);
}

void srdicko(int sx, int sy, int vel, uint16_t barva) {
  int rSrdce = max(1, vel / 2);

  // horní část srdce
  spr.fillCircle(sx - rSrdce + 1, sy - rSrdce / 2, rSrdce, barva);
  spr.fillCircle(sx + rSrdce - 1, sy - rSrdce / 2, rSrdce, barva);
  // spodní špička srdce
  spr.fillTriangle(
    sx - vel + 1, sy - rSrdce / 4,
    sx + vel - 1, sy - rSrdce / 4,
    sx, sy + vel,
    barva
  );
}

void oko(int cx, int cy, bool L_OKO, unsigned long ted) {
  // Barva oka s plynulým přechodem (0.0 = CYAN, 1.0 = RED)
  float f = constrain(fade, 0.0f, 1.0f);
  uint16_t barvaOka = tft.color565(
    (uint8_t)(f * 255),
    (uint8_t)((1.0f - f) * 255),
    (uint8_t)((1.0f - f) * 255)
  );

  int polomerOka = max(1, (int)roundf(aktualR));

  // Mrknutí jedním okem
  if (!L_OKO && aktualMrknutiOka > 0.05f) {
    if (aktualMrknutiOka < 0.5f) {
      float zmena = 1.0f - (aktualMrknutiOka * 2.0f);
      int ry = max(1, (int)(polomerOka * zmena));
      vyplnElipsu(cx, cy, polomerOka, ry, barvaOka);
    } else {
      float otevreni = (aktualMrknutiOka - 0.5f) * 2.0f;
      int h = (int)(r * 0.85f * otevreni);
      int w = (int)(r * 0.9f);
      int tloustka = 4;

      for (int i = 0; i < tloustka; i++) {
        spr.drawLine(cx - w / 2, cy - i + tloustka / 2, cx + w / 2, cy - h - i + tloustka / 2, barvaOka);
        spr.drawLine(cx - w / 2, cy - i + tloustka / 2, cx + w / 2, cy + h - i + tloustka / 2, barvaOka);
      }
    }
    return;
  }

  // pulzující srdíčka místo očí
  if (aktualSrdce > 0.05f) {
    // Jemné tlučení srdce (mění velikost podle sinusu)
    float tep = sinf(ted * 0.008f) * 2.5f;
    int velikostSrdce = max(2, (int)((r + tep) * aktualSrdce));
    uint16_t barvaSrdce = tft.color565(255, 60, 120);  // pěkná růžovo-červená

    srdicko(cx, cy, velikostSrdce, barvaSrdce);

    int vickoTop = max(0, cy - sprSize / 2);
    int vickoMaxBottom = cy + r + 3;
    int vickoLeft = cx - velikostSrdce - 2;
    int vickoWidth = velikostSrdce * 2 + 4;
    int mrknutiBottom = min(vickoMaxBottom, (cy - sprSize / 2) + (int)aktualMrknuti);
    if (mrknutiBottom > vickoTop) {
      spr.fillRect(vickoLeft, vickoTop, vickoWidth, mrknutiBottom - vickoTop, TFT_BLACK);
    }

    return;
  }

  // Základní oko
  spr.fillCircle(cx, cy, polomerOka, barvaOka);

  // Rostoucí a točící se hvězdička (PREKVAPENI)
  int zvetseni = polomerOka - r;
  if (zvetseni > 0) {
    float uhelToceni = (L_OKO ? 1 : -1) * (ted * 0.004f);
    Hvezdicka(cx, cy, zvetseni * 4 + 3, uhelToceni, TFT_YELLOW);
  }

  // Spodní víčko (RADOST)
  if ((int)aktualSpodniVicko < 50) {
    spr.fillCircle(cx, cy + (int)aktualSpodniVicko, max(polomerOka, r), TFT_BLACK);
  }

  // Šikmé mračení (VZTEK) - velikost podle aktuálního oka, ať nevyčuhují pixely
  if (aktualniEmoce == VZTEK) {
    int cutR = max(polomerOka, r) + 1;
    if (L_OKO) {
      spr.fillTriangle(cx - cutR, cy - cutR, cx + cutR, cy - cutR, cx + cutR, cy - 2, TFT_BLACK);
    } else {
      spr.fillTriangle(cx - cutR, cy - cutR, cx + cutR, cy - cutR, cx - cutR, cy - 2, TFT_BLACK);
    }
  }
  if (aktualniEmoce == SMUTEK) {
    int cutL = max(polomerOka, r) + 1;
    if (L_OKO) {
      spr.fillTriangle(cx - cutL, cy - cutL, cx + cutL, cy - cutL, cx - cutL, cy - 2, TFT_BLACK);
    } else {
      spr.fillTriangle(cx - cutL, cy - cutL, cx + cutL, cy - cutL, cx + cutL, cy - 2, TFT_BLACK);
    }
  }

  if (aktualniEmoce == STRACH) {
    int cutL = max(polomerOka, r) + 1;
    if (L_OKO) {
      spr.fillTriangle(cx - cutL, cy - cutL, cx + cutL, cy - cutL, cx - cutL, cy - 2, TFT_BLACK);
    } else {
      spr.fillTriangle(cx - cutL, cy - cutL, cx + cutL, cy - cutL, cx + cutL, cy - 2, TFT_BLACK);
    }
  }

  // Horní víčka omezíme jen na prostor daného oka, ať neřežou pusu ani druhé oko
  int vickoTop = max(0, cy - sprSize / 2);
  int vickoMaxBottom = cy + r + 3;
  int vickoLeft = cx - polomerOka - 2;
  int vickoWidth = polomerOka * 2 + 4;

  // Plynulé horní víčko (OSPALOST)
  int ospalostBottom = min(vickoMaxBottom, (cy - sprSize / 2) + (int)AktualniHVicko);
  if (ospalostBottom > vickoTop) {
    spr.fillRect(vickoLeft, vickoTop, vickoWidth, ospalostBottom - vickoTop, TFT_BLACK);
  }

  // Horní víčko (mrkání)
  int mrknutiBottom = min(vickoMaxBottom, (cy - sprSize / 2) + (int)aktualMrknuti);
  if (mrknutiBottom > vickoTop) {
    spr.fillRect(vickoLeft, vickoTop, vickoWidth, mrknutiBottom - vickoTop, TFT_BLACK);
  }
}

void loop() {
  unsigned long ted = millis();

  cteniIMU(ted);

  // --- PROBUZENÍ (otevření očí + dvojité zamrkání) ---
  if (probouziSe) {
    if (!mrka) {
      if (aktualMrknuti <= 2 && casDalsihoMrknuti == 0) {
        // oči jsou otevřené, krátká pauza před prvním/druhým mrknutím
        casDalsihoMrknuti = ted + ((zbyvaMrknutiProbuzeni == 2) ? 180 : 70);
      } else if (casDalsihoMrknuti > 0 && (int32_t)(ted - casDalsihoMrknuti) >= 0) {
        mrka = true;
        mrkaZavira = true;
        cilMrknuti = sprSize;
        casDalsihoMrknuti = 0;
      }
    } else if (mrkaZavira && aktualMrknuti >= sprSize - 2) {
      mrkaZavira = false;
      cilMrknuti = 0;
    } else if (!mrkaZavira && aktualMrknuti <= 2) {
      mrka = false;
      aktualMrknuti = 0;
      zbyvaMrknutiProbuzeni--;
      if (zbyvaMrknutiProbuzeni <= 0) {
        probouziSe = false;
        casZ = ted;
        casEmoce = ted;
        casMrknuti = ted;
        intervalMrknuti = random(2000, 5000);
      }
    }
  } else {
    // --- LOGIKA PRO NÁHODNÉ MRKÁNÍ ---

    if (mrka && (aktualniEmoce == PREKVAPENI || aktualniEmoce == ZABAVA)) {
      mrkaZavira = false;
      cilMrknuti = 0;
    }

    if (mrka && mrkaZavira && aktualMrknuti >= sprSize - 2) {
      mrkaZavira = false;
      cilMrknuti = 0;
    }

    if (mrka && !mrkaZavira && aktualMrknuti <= 2) {
      mrka = false;
      aktualMrknuti = 0;
      casMrknuti = ted;
      intervalMrknuti = random(2000, 5000);
    }

    if (!mrka && aktualniEmoce != PREKVAPENI && aktualniEmoce != ZABAVA && aktualniEmoce != MRKNUTI && ted - casMrknuti >= intervalMrknuti) {
      mrka = true;
      mrkaZavira = true;
      cilMrknuti = sprSize;
    }

    // Náhodné emoce
    if (ted - casEmoce >= IntervalEmoce) {
      casEmoce = ted;

      Emoce novaEmoce;
      do {
        novaEmoce = seznamEmoci[random(0, pocetEmoci)];
      } while (novaEmoce == aktualniEmoce);
      aktualniEmoce = novaEmoce;

      if (aktualniEmoce == ZABAVA) {
        IntervalEmoce = 5500;
      } else if (aktualniEmoce == MRKNUTI) {
        IntervalEmoce = 800; // Krátké, pohotové mrknutí na 1,8 , na esp doladit na(1800)
      } else {
        IntervalEmoce = random(5000, 10001);
      }
    }
  }

  // --- CÍLOVÉ HODNOTY PODLE EMOCE ---
  cilR = (aktualniEmoce == PREKVAPENI) ? (r + 3) : r;
  cilHVicko = (aktualniEmoce == OSPALOST) ? (sprSize / 2) : 0;
  cilSpodniVicko = (aktualniEmoce == RADOST) ? 18 : 55;
  cilFade = (aktualniEmoce == VZTEK) ? 1.0 : 0.0;
  cilMrknutiOka = (aktualniEmoce == MRKNUTI) ? 1.0f : 0.0f;
  cilSrdce = (aktualniEmoce == ZAMILOVANY) ? 1.0f : 0.0f;

  // POHYB OČÍ (360°)
  bool tociSe = false;
  if (probouziSe) {
    cilX = 0;
    cilY = 0;
  } else if (aktualniEmoce != ZABAVA) {
    if (ted - casZ >= intervalPohledu) {
      casZ = ted;
      float uhel = random(0, 360) * (PI / 180.0f);
      int nahoda = random(0, 10);
      int vzdalenost;
      if (nahoda == 0) {
        vzdalenost = 0;               // občas přesně doprostřed
      } else if (nahoda < 5) {
        vzdalenost = random(12, 26);  // mírný pohled
      } else {
        vzdalenost = random(30, 46);  // výrazný pohled víc do stran / rohů
      }
      cilX = (int)(cosf(uhel) * vzdalenost);
      cilY = (int)(sinf(uhel) * vzdalenost);
      intervalPohledu = random(2800, 6000);
    }
  } else {
    unsigned long casZabavy = ted - casEmoce;
    int polomerKr = 50;  // Okraj kulatého 240x240 displeje (upraveno pro větší oči)

    if (casZabavy < 600) {
      // fáze: Oči spadnou dolů
      cilX = 0;
      cilY = polomerKr;
    } else if (casZabavy < 3100) {
      // Zrychlující točení dokola
      tociSe = true;
      float t = (casZabavy - 600) / 1000.0f;
      float uhel = (PI / 2.0f) + (t * t * 4.0f);
      cilX = (int)(cosf(uhel) * polomerKr);
      cilY = (int)(sinf(uhel) * polomerKr);
    } else {
      // Návrat doprostřed
      cilX = 0;
      cilY = 0;
    }
  }

  // Snímky (50 FPS, bez delay)
  unsigned long rozdil = ted - posledniS;
  if (rozdil >= intervalS) {
    posledniS = ted;
    float krok = constrain((float)rozdil / (float)intervalS, 0.25f, 3.0f);

    float rychlostMrkani = probouziSe ? 0.72f : ((aktualniEmoce == OSPALOST) ? 0.12f : 0.45f);
    float rychlostPohledu = tociSe ? 0.65f : ((aktualniEmoce == OSPALOST) ? 0.08f : 0.13f);

    fade += (cilFade - fade) * min(0.10f * krok, 1.0f);
    aktualX += (cilX - aktualX) * min(rychlostPohledu * krok, 1.0f);
    aktualY += (cilY - aktualY) * min(rychlostPohledu * krok, 1.0f);
    aktualSpodniVicko += (cilSpodniVicko - aktualSpodniVicko) * min(0.18f * krok, 1.0f);
    aktualR += (cilR - aktualR) * min(0.20f * krok, 1.0f);
    AktualniHVicko += (cilHVicko - AktualniHVicko) * min(0.10f * krok, 1.0f);
    aktualMrknuti += (cilMrknuti - aktualMrknuti) * min(rychlostMrkani * krok, 1.0f);
    aktualMrknutiOka += (cilMrknutiOka - aktualMrknutiOka) * min(0.28f * krok, 1.0f);
    aktualSrdce += (cilSrdce - aktualSrdce) * min(0.22f * krok, 1.0f);

    // Pružný dojezd očí po otřesu z gyroskopu
    gyroX += (gyroCilX - gyroX) * min(0.45f * krok, 1.0f);
    gyroY += (gyroCilY - gyroY) * min(0.45f * krok, 1.0f);
    float utlum = powf(0.78f, krok);
    gyroCilX *= utlum;
    gyroCilY *= utlum;

    int tresX = 0;
    if (aktualniEmoce == STRACH) {
      // rychlé kmitání očí zleva doprava (±3 px), nepřeskakuje ani při pomalejších snímcích
      static unsigned long casKmitu = 0;
      static bool kmitVlevo = false;
      if (ted - casKmitu >= 35) {
        casKmitu = ted;
        kmitVlevo = !kmitVlevo;
      }
      tresX = kmitVlevo ? -3 : 3;
    }

    int posunX = constrain((int)roundf(aktualX + gyroX) + tresX, -48, 48);
    int posunY = constrain((int)roundf(aktualY + gyroY), -48, 48);
    int vyska = jePusaVidet(ted) ? oblicejH : vyskaJenOci;

    // Vykreslíme celý obličej do jednoho spritu
    spr.fillScreen(TFT_BLACK);
    if (jePusaVidet(ted)) {
      pusa(stredOciX, stredOciY + 70, ted);
    }
    oko(stredOciX - 36, stredOciY, true, ted);
    oko(stredOciX + 36, stredOciY, false, ted);

    // Pošleme na displej (jen viditelnou část spritu)
    int novyX = x + posunX - stredOciX;
    int novyY = y + posunY - stredOciY;
    posliSprite(novyX, novyY, oblicejW, vyska);

    // Smažeme jen to, co zbylo po minulém snímku (nic nebliká)
    bool zmena = !maPredchoziSnimek || staryX != novyX || staryY != novyY || staryW != oblicejW || staryH != vyska;
    if (maPredchoziSnimek && zmena) {
      smazZbytek(staryX, staryY, staryW, staryH, novyX, novyY, oblicejW, vyska);
    }

    staryX = novyX;
    staryY = novyY;
    staryW = oblicejW;
    staryH = vyska;
    maPredchoziSnimek = true;
  }
}
