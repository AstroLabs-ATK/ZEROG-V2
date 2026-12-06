// The module suite is compiled twice: suite_o2.cpp (as the plugins build) and suite_o3.cpp (-O3 -ffast-math, auto-vectorised).
// Each copy lives in its own namespace so the two builds of the same classes never mix at link time.
#pragma once
#define ZG_SUITE_DECL(ns)                                              \
  namespace ns {                                                       \
  void runModules(bool full);                                          \
  void runTubeF();                                                     \
  void runRacksOnly();                                                 \
  void* makeRacks(int cfg);                                            \
  void processRacks(void* r, float* l, float* rr, int n);              \
  void freeRacks(void* r);                                             \
  void jobTexture(void*);                                              \
  void jobChar(void*);                                                 \
  }
ZG_SUITE_DECL(v_o2)
ZG_SUITE_DECL(v_o3)
