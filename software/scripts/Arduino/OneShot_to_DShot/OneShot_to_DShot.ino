/*
 * OneShot125 to DShot Protocol Translator
 * FOR TEENSY 4.0 - READY TO UPLOAD
 * 
 * INSTRUCTIONS:
 * 1. Save this file as: OneShot_to_DShot.ino
 * 2. Open in Arduino IDE
 * 3. Select: Tools → Board → Teensy 4.0
 * 4. Select: Tools → USB Type → Serial
 * 5. Select: Tools → CPU Speed → 600 MHz
 * 6. Click Upload button
 * 7. Open Serial Monitor (115200 baud) to see output
 */

// ============================================================================
// PIN CONFIGURATION - CHANGE THESE TO MATCH YOUR WIRING
// ============================================================================

#define NUM_CHANNELS 6

// Input pins (OneShot125 from flight controller)
const uint8_t INPUT_PINS[NUM_CHANNELS] = {15, 16, 17, 20, 21, 22};

// Output pins (DShot to ESCs)
const uint8_t OUTPUT_PINS[NUM_CHANNELS] = {6, 7, 8, 9, 10, 11};

// ============================================================================
// PROTOCOL CONFIGURATION
// ============================================================================

#define DSHOT_SPEED 150         // Options: 150, 300, 600, 1200
#define ONESHOT_MIN_US 125      // OneShot minimum pulse width
#define ONESHOT_MAX_US 250      // OneShot maximum pulse width
#define DSHOT_THROTTLE_MIN 48   // Min DShot value (0-47 are commands)
#define DSHOT_THROTTLE_MAX 2047 // Max DShot value

// ============================================================================
// DSHOT TIMING (DO NOT CHANGE)
// ============================================================================

#if DSHOT_SPEED == 150
    #define DSHOT_BIT_TIME_NS 6670
    #define DSHOT_T0H_NS 2500
    #define DSHOT_T1H_NS 5000
#elif DSHOT_SPEED == 300
    #define DSHOT_BIT_TIME_NS 3330
    #define DSHOT_T0H_NS 1250
    #define DSHOT_T1H_NS 2500
#elif DSHOT_SPEED == 600
    #define DSHOT_BIT_TIME_NS 1670
    #define DSHOT_T0H_NS 625
    #define DSHOT_T1H_NS 1250
#elif DSHOT_SPEED == 1200
    #define DSHOT_BIT_TIME_NS 830
    #define DSHOT_T0H_NS 313
    #define DSHOT_T1H_NS 625
#endif

// ============================================================================
// CHANNEL DATA STRUCTURE
// ============================================================================

typedef struct {
    volatile uint32_t pulseStart;
    volatile uint32_t pulseWidth;
    volatile bool pulseActive;
    uint16_t dshotValue;
    bool updated;
} ChannelData_t;

static ChannelData_t channels[NUM_CHANNELS];

// ============================================================================
// ONESHOT INPUT CAPTURE (Interrupt Handlers)
// ============================================================================

void handleInterrupt(uint8_t ch) {
    uint32_t now = micros();
    bool pinState = digitalReadFast(INPUT_PINS[ch]);
    
    if (pinState) {
        // Rising edge - pulse start
        channels[ch].pulseStart = now;
        channels[ch].pulseActive = true;
    } else if (channels[ch].pulseActive) {
        // Falling edge - pulse end
        uint32_t width = now - channels[ch].pulseStart;
        
        // Validate OneShot range
        if (width >= ONESHOT_MIN_US - 10 && width <= ONESHOT_MAX_US + 10) {
            channels[ch].pulseWidth = width;
            channels[ch].updated = true;
        }
        channels[ch].pulseActive = false;
    }
}

// Individual interrupt handlers for each channel
void ISR_CH0() { handleInterrupt(0); }
void ISR_CH1() { handleInterrupt(1); }
void ISR_CH2() { handleInterrupt(2); }
void ISR_CH3() { handleInterrupt(3); }
void ISR_CH4() { handleInterrupt(4); }
void ISR_CH5() { handleInterrupt(5); }

// ============================================================================
// DSHOT ENCODER
// ============================================================================

uint8_t calculateCRC(uint16_t value) {
    uint16_t crc = 0;
    for (int i = 0; i < 3; i++) {
        crc ^= (value >> (i * 4)) & 0x0F;
    }
    return crc & 0x0F;
}

uint16_t encodeDshotFrame(uint16_t throttle, bool telemetry = false) {
    // Clamp throttle
    if (throttle > 0 && throttle < DSHOT_THROTTLE_MIN) {
        throttle = DSHOT_THROTTLE_MIN;
    }
    if (throttle > DSHOT_THROTTLE_MAX) {
        throttle = DSHOT_THROTTLE_MAX;
    }
    
    // Build frame
    uint16_t frame = (throttle << 1) | (telemetry ? 1 : 0);
    uint8_t crc = calculateCRC(frame);
    frame = (frame << 4) | crc;
    
    return frame;
}

void sendDshot(uint8_t channel, uint16_t throttle) {
    if (channel >= NUM_CHANNELS) return;
    
    uint16_t frame = encodeDshotFrame(throttle);
    uint8_t pin = OUTPUT_PINS[channel];
    
    // Calculate timing
    uint32_t cyclesPerNs = F_CPU / 1000000000UL;
    uint32_t bitPeriodCycles = (DSHOT_BIT_TIME_NS * cyclesPerNs);
    uint32_t bit0Cycles = (DSHOT_T0H_NS * cyclesPerNs);
    uint32_t bit1Cycles = (DSHOT_T1H_NS * cyclesPerNs);
    
    // Disable interrupts for precise timing
    noInterrupts();
    
    // Send 16 bits
    for (int i = 15; i >= 0; i--) {
        bool bit = (frame >> i) & 0x01;
        
        // High pulse
        digitalWriteFast(pin, HIGH);
        delayNanoseconds(bit ? DSHOT_T1H_NS : DSHOT_T0H_NS);
        
        // Low pulse
        digitalWriteFast(pin, LOW);
        uint32_t lowTime = DSHOT_BIT_TIME_NS - (bit ? DSHOT_T1H_NS : DSHOT_T0H_NS);
        delayNanoseconds(lowTime);
    }
    
    interrupts();
    
    // Frame spacing
    delayMicroseconds(2);
}

// ============================================================================
// PROTOCOL CONVERSION
// ============================================================================

uint16_t oneShotToDshot(uint32_t oneShotPulseUs) {
    // Clamp input
    if (oneShotPulseUs < ONESHOT_MIN_US) oneShotPulseUs = ONESHOT_MIN_US;
    if (oneShotPulseUs > ONESHOT_MAX_US) oneShotPulseUs = ONESHOT_MAX_US;
    
    // Map OneShot to DShot range
    float normalized = (float)(oneShotPulseUs - ONESHOT_MIN_US) / 
                      (ONESHOT_MAX_US - ONESHOT_MIN_US);
    
    return DSHOT_THROTTLE_MIN + 
           (uint16_t)(normalized * (DSHOT_THROTTLE_MAX - DSHOT_THROTTLE_MIN));
}

void processChannels() {
    for (uint8_t ch = 0; ch < NUM_CHANNELS; ch++) {
        if (channels[ch].updated) {
            channels[ch].dshotValue = oneShotToDshot(channels[ch].pulseWidth);
            channels[ch].updated = false;
            sendDshot(ch, channels[ch].dshotValue);
        }
    }
}

// ============================================================================
// SETUP - Runs once at startup
// ============================================================================

void setup() {
    // Start serial communication
    Serial.begin(115200);
    while (!Serial && millis() < 4000) {
        // wait for Serial Monitor (max 4s)
    }
    delay(1000);
    
    Serial.println("\n======================================");
    Serial.println("  OneShot to DShot Translator v1.0");
    Serial.println("  Teensy 4.0 Implementation");
    Serial.println("======================================");
    Serial.print("CPU Frequency: ");
    Serial.print(F_CPU / 1000000);
    Serial.println(" MHz");
    Serial.print("DShot Speed: DShot");
    Serial.println(DSHOT_SPEED);
    Serial.print("Channels: ");
    Serial.println(NUM_CHANNELS);
    Serial.println("======================================\n");
    
    // Initialize input pins
    Serial.println("Initializing inputs...");
    for (uint8_t ch = 0; ch < NUM_CHANNELS; ch++) {
        pinMode(INPUT_PINS[ch], INPUT);
        channels[ch].pulseStart = 0;
        channels[ch].pulseWidth = 0;
        channels[ch].pulseActive = false;
        channels[ch].dshotValue = 0;
        channels[ch].updated = false;
    }
    
    // Attach interrupts
    attachInterrupt(digitalPinToInterrupt(INPUT_PINS[0]), ISR_CH0, CHANGE);
    if (NUM_CHANNELS > 1) attachInterrupt(digitalPinToInterrupt(INPUT_PINS[1]), ISR_CH1, CHANGE);
    if (NUM_CHANNELS > 2) attachInterrupt(digitalPinToInterrupt(INPUT_PINS[2]), ISR_CH2, CHANGE);
    if (NUM_CHANNELS > 3) attachInterrupt(digitalPinToInterrupt(INPUT_PINS[3]), ISR_CH3, CHANGE);
    if (NUM_CHANNELS > 4) attachInterrupt(digitalPinToInterrupt(INPUT_PINS[4]), ISR_CH4, CHANGE);
    if (NUM_CHANNELS > 5) attachInterrupt(digitalPinToInterrupt(INPUT_PINS[5]), ISR_CH5, CHANGE);
    
    Serial.println("✓ OneShot input configured");
    
    // Initialize output pins
    Serial.println("Initializing outputs...");
    for (uint8_t ch = 0; ch < NUM_CHANNELS; ch++) {
        pinMode(OUTPUT_PINS[ch], OUTPUT);
        digitalWrite(OUTPUT_PINS[ch], LOW);
    }
    Serial.println("✓ DShot output configured");
    
    // Test beep ESCs
    Serial.println("\nTesting ESC communication...");
    delay(2000);

    for (uint8_t ch = 0; ch < NUM_CHANNELS; ch++) {
        Serial.print("Beeping ESC ");
        Serial.println(ch + 1);

        uint32_t start = millis();
        while (millis() - start < 150) {  // 600ms continuous
            sendDshot(ch, 1);             // Beep 1 command
            delayMicroseconds(200);       // ~5 kHz frame rate
        }

        delay(500);
    }

    
    Serial.println("\n✓ System ready!");
    Serial.println("Waiting for OneShot signals...\n");
    Serial.println("Format: CH# | OneShot(μs) → DShot(value)");
    Serial.println("----------------------------------------");
}

// ============================================================================
// LOOP - Runs continuously
// ============================================================================

void loop() {
    // Process incoming signals
    processChannels();
    
    // Print debug info every 500ms
    static uint32_t lastPrint = 0;
    if (millis() - lastPrint > 500) {
        bool anyActive = false;
        
        for (uint8_t ch = 0; ch < NUM_CHANNELS; ch++) {
            if (channels[ch].pulseWidth > 0) {
                anyActive = true;
                Serial.print("CH");
                Serial.print(ch);
                Serial.print(": ");
                Serial.print(channels[ch].pulseWidth);
                Serial.print("μs → ");
                Serial.print(channels[ch].dshotValue);
                Serial.print("  ");
            }
        }
        
        if (anyActive) {
            Serial.println();
        }
        
        lastPrint = millis();
    }
    static uint32_t lastDshot = 0;

    if (micros() - lastDshot > 500) { // 2 kHz refresh
        for (uint8_t ch = 0; ch < 4; ch++) {
            sendDshot(ch, channels[ch].dshotValue);
        }
        lastDshot = micros();
}

}

// ============================================================================
// END OF CODE
// ============================================================================

/*
 * WIRING GUIDE:
 * 
 * Flight Controller → Teensy 4.0 → ESCs
 * 
 * FC Motor 1 (OneShot) → Pin 0 → Pin 6 (DShot) → ESC 1
 * FC Motor 2 (OneShot) → Pin 1 → Pin 7 (DShot) → ESC 2
 * FC Motor 3 (OneShot) → Pin 2 → Pin 8 (DShot) → ESC 3
 * FC Motor 4 (OneShot) → Pin 3 → Pin 9 (DShot) → ESC 4
 * 
 * FC GND → Teensy GND → ESC GND (CRITICAL!)
 * FC 5V  → Teensy VIN (optional)
 * 
 * SAFETY:
 * - Remove propellers before testing
 * - Verify ground connections
 * - Test one motor at a time
 * - Check Serial Monitor for signal confirmation
 */
