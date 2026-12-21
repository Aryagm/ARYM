/* Ppmd8Dec.c -- PPMdI Decoder
2017-04-03 : Igor Pavlov : Public domain
This code is based on:
  PPMd var.I (2002): Dmitry Shkarin : Public domain
  Carryless rangecoder (1999): Dmitry Subbotin : Public domain */

#include "Ppmd8.h"
#include "calibrate.h"
#include <stdlib.h>

#define kTop (1 << 24)
#define kBot (1 << 15)

Bool Ppmd8_RangeDec_Init(CPpmd8 *p) {
  unsigned i;

  p->Low = 0;
  p->Range = 0xFFFFFFFF;
  p->Code = 0;
  for (i = 0; i < 4; i++)
    p->Code = (p->Code << 8) | IByteIn_Read(p->Stream.In);
  return (p->Code < 0xFFFFFFFF);
}

static UInt32 RangeDec_GetThreshold(CPpmd8 *p, UInt32 total) {
  return p->Code / (p->Range /= total);
}

static void RangeDec_Decode(CPpmd8 *p, UInt32 start, UInt32 size) {
  start *= p->Range;
  p->Low += start;
  p->Code -= start;
  p->Range *= size;

  while ((p->Low ^ (p->Low + p->Range)) < kTop ||
         (p->Range < kBot && ((p->Range = (0 - p->Low) & (kBot - 1)), 1))) {
    p->Code = (p->Code << 8) | IByteIn_Read(p->Stream.In);
    p->Range <<= 8;
    p->Low <<= 8;
  }
}

#define MASK(sym) ((signed char *)charMask)[sym]

// Binary splits have a 14-bit scale. The threshold product fits UInt32.
static int decodeSymbol(Predictor *state, CPpmd8 *p) {
  size_t charMask[256 / sizeof(size_t)];
  if (p->MinContext->NumStats != 0) {
    CPpmd_State *s = Ppmd8_GetStats(p, p->MinContext);
    unsigned total = p->MinContext->SummFreq, rest = total - s->Freq;
    int qa = predict(state, p, (s->Freq << 14) / total, s->Symbol, s->Freq, 1);
    unsigned i;
    UInt32 count, hiCnt;
    if (p->Code < (p->Range >>= 14) * qa) {
      Byte symbol;
      RangeDec_Decode(p, 0, qa);
      learn(state, qa, 1);
      p->FoundState = s;
      symbol = s->Symbol;
      Ppmd8_Update1_0(p);
      observe(state, symbol);
      return symbol;
    }
    RangeDec_Decode(p, qa, 16384 - qa);
    learn(state, qa, 0);
    count = RangeDec_GetThreshold(p, rest);
    hiCnt = 0;
    p->PrevSuccess = 0;
    i = p->MinContext->NumStats;
    do {
      if ((hiCnt += (++s)->Freq) > count) {
        Byte symbol;
        RangeDec_Decode(p, hiCnt - s->Freq, s->Freq);
        p->FoundState = s;
        symbol = s->Symbol;
        Ppmd8_Update1(p);
        observe(state, symbol);
        return symbol;
      }
    } while (--i);
    if (count >= rest)
      return -2;
    RangeDec_Decode(p, hiCnt, rest - hiCnt);
    PPMD_SetAllBitsIn256Bytes(charMask);
    MASK(s->Symbol) = 0;
    i = p->MinContext->NumStats;
    do {
      MASK((--s)->Symbol) = 0;
    } while (--i);
  } else {
    UInt16 *prob = Ppmd8_GetBinSumm(p);
    CPpmd_State *only = Ppmd8Context_OneState(p->MinContext);
    int q = predict(state, p, *prob, only->Symbol, only->Freq, 0);
    if (p->Code < (p->Range >>= 14) * q) {
      Byte symbol;
      RangeDec_Decode(p, 0, q);
      learn(state, q, 1);
      *prob = (UInt16)PPMD_UPDATE_PROB_0(*prob);
      symbol = (p->FoundState = Ppmd8Context_OneState(p->MinContext))->Symbol;
      Ppmd8_UpdateBin(p);
      observe(state, symbol);
      return symbol;
    }
    RangeDec_Decode(p, q, (1 << 14) - q);
    learn(state, q, 0);
    *prob = (UInt16)PPMD_UPDATE_PROB_1(*prob);
    p->InitEsc = PPMD8_kExpEscape[*prob >> 10];
    PPMD_SetAllBitsIn256Bytes(charMask);
    MASK(Ppmd8Context_OneState(p->MinContext)->Symbol) = 0;
    p->PrevSuccess = 0;
  }
  for (;;) {
    CPpmd_State *ps[256], *s;
    UInt32 freqSum, count, hiCnt;
    CPpmd_See *see;
    unsigned i, num, numMasked = p->MinContext->NumStats;
    do {
      p->OrderFall++;
      if (!p->MinContext->Suffix)
        return -1;
      p->MinContext = Ppmd8_GetContext(p, p->MinContext->Suffix);
    } while (p->MinContext->NumStats == numMasked);
    hiCnt = 0;
    s = Ppmd8_GetStats(p, p->MinContext);
    i = 0;
    num = p->MinContext->NumStats - numMasked;
    do {
      int k = (int)(MASK(s->Symbol));
      hiCnt += (s->Freq & k);
      ps[i] = s++;
      i -= k;
    } while (i != num);

    see = Ppmd8_MakeEscFreq(p, numMasked, &freqSum);
    freqSum += hiCnt;
    count = RangeDec_GetThreshold(p, freqSum);

    if (count < hiCnt) {
      Byte symbol;
      CPpmd_State **pps = ps;
      for (hiCnt = 0; (hiCnt += (*pps)->Freq) <= count; pps++)
        ;
      s = *pps;
      RangeDec_Decode(p, hiCnt - s->Freq, s->Freq);
      Ppmd_See_Update(see);
      p->FoundState = s;
      symbol = s->Symbol;
      Ppmd8_Update2(p);
      observe(state, symbol);
      return symbol;
    }
    if (count >= freqSum)
      return -2;
    RangeDec_Decode(p, hiCnt, freqSum - hiCnt);
    see->Summ = (UInt16)(see->Summ + freqSum);
    do {
      MASK(ps[--i]->Symbol) = 0;
    } while (i != 0);
  }
}

int decodeBuffer(CPpmd8 *p, Byte *data, size_t n) {
  Predictor *state = malloc(sizeof(Predictor));
  if (!state)
    return 0;
  reset_model(state);
  size_t i = 0;
  for (; i < n; i++) {
    int c = decodeSymbol(state, p);
    if (c < 0)
      break;
    data[i] = c;
  }
  int ok = i == n && decodeSymbol(state, p) == -1;
  free(state);
  return ok;
}

int decodePart(CPpmd8 *p, void *s, Byte *data, size_t n) {
  for (size_t i = 0; i < n; i++) {
    int c = decodeSymbol(s, p);
    if (c < 0)
      return 0;
    data[i] = (Byte)c;
  }
  return 1;
}
