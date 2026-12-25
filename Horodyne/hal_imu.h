#pragma once
// QMI8658: Level readings, step samples (FIFO), wake-on-motion, and the gyroscope for the Mouse app.
#include <Arduino.h>

bool     imuBegin();                              // false if the chip doesn't answer
bool     imuReadAccel(float &x, float &y, float &z); // in g
bool     imuFacingUp();                           // for raise-to-wake (see IMU_FACE_* in config.h)
void     imuArmWakeOnMotion();                    // before light sleep
void     imuDisarmWakeOnMotion();                 // after waking
extern uint16_t imuRestarts;                      // times the FIFO had to be started again
int      imuReadSamples(float *g, int max);       // buffered samples as |a| in g, oldest first; -1 = no IMU
// Mouse mode turns the gyroscope on. No steps meanwhile: with both sensors on, the accelerometer
// runs at another rate and the FIFO mixes in gyroscope samples. Off restarts the steps.
bool     imuMouseMode(bool on);
bool     imuReadMotion(float dps[3], float g[3]); // rotation and acceleration, chip axes; mouse mode only
void     imuDebugPrint();                         // "imu" over serial: axes, wake line and motion registers