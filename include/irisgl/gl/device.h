/* device.h - the device numbers of the IRIS GL event queue in softgl.
 *
 * qdevice, qread, getbutton and getvaluator use these numbers. The
 * values are those of IRIS GL, so that programs compile without
 * changes. softgl wrote this header from the description of the
 * devices. docs/irisgl.md tells which devices each window system sends.
 *
 * Part of clang-retro softgl, a software implementation of OpenGL.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#ifndef IRISGL_DEVICE_H
#define IRISGL_DEVICE_H

/* The first number of each class of device. */
#define NULLDEV 0
#define BUTOFFSET 1
#define VALOFFSET 256
#define PSEUDOFFSET 512

/* Mouse buttons. */
#define LEFTMOUSE 103
#define MIDDLEMOUSE 102
#define RIGHTMOUSE 101
#define MENUBUTTON RIGHTMOUSE

/* Keys. The number is the place of the key on the keyboard, not a character. */
#define AKEY 11
#define BKEY 36
#define CKEY 28
#define DKEY 18
#define EKEY 17
#define FKEY 19
#define GKEY 26
#define HKEY 27
#define IKEY 40
#define JKEY 34
#define KKEY 35
#define LKEY 42
#define MKEY 44
#define NKEY 37
#define OKEY 41
#define PKEY 48
#define QKEY 10
#define RKEY 24
#define SKEY 12
#define TKEY 25
#define UKEY 33
#define VKEY 29
#define WKEY 16
#define XKEY 21
#define YKEY 32
#define ZKEY 20
#define ZEROKEY 46
#define ONEKEY 8
#define TWOKEY 14
#define THREEKEY 15
#define FOURKEY 22
#define FIVEKEY 23
#define SIXKEY 30
#define SEVENKEY 31
#define EIGHTKEY 38
#define NINEKEY 39
#define BREAKKEY 1
#define SETUPKEY 2
#define CTRLKEY 3
#define LEFTCTRLKEY CTRLKEY
#define CAPSLOCKKEY 4
#define RIGHTSHIFTKEY 5
#define LEFTSHIFTKEY 6
#define NOSCRLKEY 13
#define ESCKEY 7
#define TABKEY 9
#define RETKEY 51
#define SPACEKEY 83
#define LINEFEEDKEY 60
#define BACKSPACEKEY 61
#define DELKEY 62
#define SEMICOLONKEY 43
#define PERIODKEY 52
#define COMMAKEY 45
#define QUOTEKEY 50
#define ACCENTGRAVEKEY 55
#define MINUSKEY 47
#define VIRGULEKEY 53
#define BACKSLASHKEY 57
#define EQUALKEY 54
#define LEFTBRACKETKEY 49
#define RIGHTBRACKETKEY 56
#define LEFTARROWKEY 73
#define DOWNARROWKEY 74
#define RIGHTARROWKEY 80
#define UPARROWKEY 81
#define PAD0 59
#define PAD1 58
#define PAD2 64
#define PAD3 65
#define PAD4 63
#define PAD5 69
#define PAD6 70
#define PAD7 67
#define PAD8 68
#define PAD9 75
#define PADPF1 72
#define PADPF2 71
#define PADPF3 79
#define PADPF4 78
#define PADPERIOD 66
#define PADMINUS 76
#define PADCOMMA 77
#define PADENTER 82
#define LEFTALTKEY 143
#define RIGHTALTKEY 144
#define RIGHTCTRLKEY 145
#define F1KEY 146
#define F2KEY 147
#define F3KEY 148
#define F4KEY 149
#define F5KEY 150
#define F6KEY 151
#define F7KEY 152
#define F8KEY 153
#define F9KEY 154
#define F10KEY 155
#define F11KEY 156
#define F12KEY 157
#define PRINTSCREENKEY 158
#define SCROLLLOCKKEY 159
#define PAUSEKEY 160
#define INSERTKEY 161
#define HOMEKEY 162
#define PAGEUPKEY 163
#define ENDKEY 164
#define PAGEDOWNKEY 165
#define NUMLOCKKEY 166
#define PADVIRGULEKEY 167
#define PADASTERKEY 168
#define PADPLUSKEY 169

/* Valuators. */
#define MOUSEX 266
#define MOUSEY 267

/* Pseudo devices. KEYBD gives the ASCII code of a key as the value. */
#define KEYBD 513
#define RAWKEYBD 514
#define REDRAW 528
#define INPUTCHANGE 534
#define QFULL 535
#define WINFREEZE 539
#define WINTHAW 540
#define REDRAWICONIC 541
#define WINQUIT 542
#define DEPTHCHANGE 543
#define WINSHUT 546
#define WINCLOSE 537

/* Timers: noise gives the ticks between events. */
#define TIMER0 515
#define TIMER1 516
#define TIMER2 517
#define TIMER3 518

#endif /* IRISGL_DEVICE_H */
