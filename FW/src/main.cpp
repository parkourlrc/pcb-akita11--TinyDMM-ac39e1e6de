#include <Arduino.h>
#include <M5Unified.h>

// Range[0]: G39
// Range[1]: G38
// Range[2]: G5
// Range[3]: G6
// Vmeas   : G8
// Bz      : G7

// Circuit Configuration:
// +3.3V --- [Rref] --Vin-- [Rtarget] -- GND
// Vin -- [510k] -- Vmeas -- [510k] -- GND
//
// Rref is selected by Range[0..3]:
//  Range[0]=0 (other Range[]=1) -> Rref = 100
//  Range[1]=0 (other Range[]=1) -> Rref = 1k
//  Range[2]=0 (other Range[]=1) -> Rref = 10k
//  Range[3]=0 (other Range[]=1) -> Rref = 100k

// Button clicked -> change range (round-robin):
//  1. Rref=100
//  2. Rref=1k
//  3. Rref=10k
//  4. Rref=100k
//  5. Rref=no select (all Range[] = 1)

// show Rref and Vmeas on the display

static const int PIN_RANGE[4] = {39, 38, 5, 6};
static const int PIN_VMEAS = 8;
static const int PIN_BZ    = 7;

// state 0=1k, 1-4: Rref=100/1k/10k/100k, state 5: no select
static const char*  RREF_LABEL[6] = {"1k", "100", "1k", "10k", "100k", "---"};
static const float  RREF_VAL[6]   = {1000.0f, 100.0f, 1000.0f, 10000.0f, 100000.0f, 0.0f}; // 0 for no select
static const float  RDIV = 1020000.0f; // 510k + 510k (measurement divider total)
static const float  VSUPPLY = 3.3f;

uint16_t textColor = TFT_WHITE;

static int rangeState = 0; // start with no select

static void applyRange(int state) {
    for (int i = 0; i < 4; i++) {
        digitalWrite(PIN_RANGE[i], HIGH);
    }
		switch(state){
				case 0: digitalWrite(PIN_RANGE[1], LOW); break; // Rref=1k
				case 1: digitalWrite(PIN_RANGE[0], LOW); break; // Rref=100
				case 2: digitalWrite(PIN_RANGE[1], LOW); break; // Rref=1k
				case 3: digitalWrite(PIN_RANGE[2], LOW); break; // Rref=10k
				case 4: digitalWrite(PIN_RANGE[3], LOW); break; // Rref=100k
				case 5: break;
				default: break; // no select
		}
}

// for state=0 (resisor check mode)
float Rstd = 1000; // [ohm]
float Rmin = Rstd * 0.9; // -10%
float Rmax = Rstd * 1.1; // +10%
float Rdisconnect = Rstd * 10;
float Ropen = 1e6;

// Solve for Rtarget from Vmeas:
//   Vin = 2*Vmeas  (from 510k/510k divider)
//   R_load = Rtarget || RDIV
//   Vin = VSUPPLY * R_load / (Rref + R_load)
//   => R_load = 2*Vmeas*Rref / (VSUPPLY - 2*Vmeas)
//   => Rtarget = R_load * RDIV / (RDIV - R_load)
// Returns negative value on open circuit or error.
static float calcResistance(int state, float vmeas) {
    float vin = 2.0f * vmeas;
    float denom = VSUPPLY - vin;
    if (denom <= 0.0f) return Ropen; // open circuit / out of range

    float rref = RREF_VAL[state];
    float rload = vin * rref / denom;

    float rdenom = RDIV - rload;
    if (rdenom <= 0.0f) return Ropen; // open circuit

    return rload * RDIV / rdenom;
}

static void splitResistance(float r, char* num, size_t nlen, char* unit, size_t ulen) {
    if (r < 0.0f) {
        snprintf(num, nlen, "OL");
        snprintf(unit, ulen, "");
    } else if (r < 1000.0f) {
        snprintf(num, nlen, "%.1f", r);
        snprintf(unit, ulen, "Ohm");
    } else if (r < 1000000.0f) {
        snprintf(num, nlen, "%.2f", r / 1000.0f);
        snprintf(unit, ulen, "kOhm");
    } else {
        snprintf(num, nlen, "%.2f", r / 1000000.0f);
        snprintf(unit, ulen, "MOhm");
    }
}

// Draw large value on valY, unit right-aligned on unitY
static void drawValueWithUnit(const char* val, const char* unit, int valY, int unitY) {
    M5.Display.setTextSize(3);
    M5.Display.setCursor(4, valY);
    M5.Display.print(val);
    if (unit[0] != '\0') {
        int uw = M5.Display.textWidth(unit);
        M5.Display.setCursor(M5.Display.width() - uw - 4, unitY);
        M5.Display.print(unit);
    }
}

static void drawDisplay(int state, float vmeas, float resistance) {
    M5.Display.fillScreen(TFT_BLACK);
    M5.Display.setTextColor(textColor, TFT_BLACK);

    // Rref label (always shown, small)
    M5.Display.setTextSize(2);
    M5.Display.setCursor(4, 4);
		if (state == 0)
	    M5.Display.printf("ResCheck(%s)", RREF_LABEL[state]);
		else
	    M5.Display.printf("Rref:%s", RREF_LABEL[state]);

    if (state == 5) {
        // No select: show Vin (= 2*Vmeas)
        float vin = 2.0f * vmeas;
        M5.Display.setTextSize(2);
        M5.Display.setCursor(4, 44);
        M5.Display.print("Vin:");
        char nbuf[16];
        snprintf(nbuf, sizeof(nbuf), "%.3f", vin);
        drawValueWithUnit(nbuf, "V", 68, 96);
    } else {
        // Range selected: show R only
        char nbuf[16], ubuf[16];
        splitResistance(resistance, nbuf, sizeof(nbuf), ubuf, sizeof(ubuf));
        M5.Display.setTextSize(2);
        M5.Display.setCursor(4, 44);
        M5.Display.print("R:");
        drawValueWithUnit(nbuf, ubuf, 68, 96);
    }
}

void setup() {
    M5.begin();

    for (int i = 0; i < 4; i++) {
        pinMode(PIN_RANGE[i], OUTPUT);
        digitalWrite(PIN_RANGE[i], HIGH);
    }
    pinMode(PIN_VMEAS, INPUT);
    pinMode(PIN_BZ, OUTPUT);
    digitalWrite(PIN_BZ, LOW);

    M5.Display.fillScreen(TFT_BLACK);
		applyRange(rangeState);
    drawDisplay(rangeState, 0.0f, -1.0f);
}

uint8_t st, st0 = 0; // previous state for buzzer/LED

void loop() {
    M5.update();

    if (M5.BtnA.wasClicked()) {
        rangeState = (rangeState + 1) % 6;
        applyRange(rangeState);
        tone(PIN_BZ, 440, 100);
    }

    static unsigned long lastUpdate = 0;
    unsigned long now = millis();
    if (now - lastUpdate >= 200) {
        lastUpdate = now;
				uint32_t s_vmeas = 0;
				#define N_AVERAGE 10
				for (uint8_t i = 0; i < N_AVERAGE; i++){
					s_vmeas = s_vmeas + analogRead(PIN_VMEAS);
				}
        float vmeas = s_vmeas / (float)N_AVERAGE / 1000.0f;
        float resistance = (rangeState < 5) ? calcResistance(rangeState, vmeas) : -1.0f;
        drawDisplay(rangeState, vmeas, resistance);
				if (rangeState == 0){
					if (resistance > Rmin && resistance < Rmax){
						// OK
						st = 1;
					}
					else if (resistance < Rmin) {
						// R is too small
						st = 2;
					}
					else if (resistance > Rmax && resistance < Rdisconnect) {
					// R is too large
						st = 3;
					}
					else {
						// disconnected / idle
						st = 0;
					}
					if (st != st0){
						switch (st){
							case 0: tone(PIN_BZ, 0);   textColor = TFT_WHITE; break; // white / disconnected 
							case 1: tone(PIN_BZ, 440); textColor = TFT_GREEN; break; // green / OK
							case 2: tone(PIN_BZ, 880); textColor = TFT_RED; break; // red / too small
							case 3: tone(PIN_BZ, 220); textColor = TFT_PURPLE; break; // purple / too large
						}
						st0 = st;
					}
				}
				else{
					tone(PIN_BZ, 0);
					textColor = TFT_WHITE;
				}
    }
}
