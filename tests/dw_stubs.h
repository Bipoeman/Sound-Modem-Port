#ifndef DW_STUBS_H
#define DW_STUBS_H
#include "UZ7HOStuff.h"

#define ARDOPBufferSize 12000 * 100
extern short ARDOPTXBuffer[4][ARDOPBufferSize];
extern int ARDOPTXLen[4];
extern short txdelay[5];
extern unsigned short tx_baudrate[5];
extern TStringList detect_list[5];

void init_HS(int snd_ch, int baud, int upsample, int framing);
void dw9600ProcessSample(int snd_ch, short Sample);
void RUHEncode(unsigned char *Data, int Len, int chan);
string *newString(void);
void freeString(string *s);
#endif
