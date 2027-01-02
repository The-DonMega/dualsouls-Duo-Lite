#pragma once
#include <jni.h>
#define DUOLITE_LAYOUT "{\"bgMask\":64,\"zoomMul\":0.704,\"panX\":-3.45,\"panY\":0.39,\"compAreaNameY\":0.45,\"compEquipRowY\":0.82," \
  "\"compAreaNameScale\":1.0,\"compStatsScale\":0.866,\"compTabScale\":2.339,\"compEquipRowScale\":0.242,\"compNoMapScale\":1.559," \
  "\"compDetailFont\":8.8,\"compNameFont\":11.0,\"compCtrlFont\":6.6,\"compCharmsNameFont\":9.9,\"compCharmsDescFont\":7.15," \
  "\"compFrameScale\":1.27,\"compSepW\":0.92,\"compTabY\":-1.058,\"compMapMargin\":0.108,\"compCharmsGridPct\":0.706," \
  "\"compCharmOffY\":0.095,\"compPaneZoom\":0.74,\"compMapCenterY\":-0.045,\"compInvOffX\":0.369,\"compCtrlPressDY\":-0.75," \
  "\"compCharmsNameX\":-0.684,\"compCharmsDescWidth\":20.2,\"compCharmsLineSpacing\":-25.0}\n"
// Applies duolite.cfg. Call once per frame on Unity's main thread. Returns the GL id of the bottom
// texture if it was recreated, else 0.
extern int duolite_nobackdrop;   // main thread only
int duolite_tick(void);
void duolite_java(JNIEnv* env, jclass c);   // the app's touch class
extern volatile int duolite_nosync;
