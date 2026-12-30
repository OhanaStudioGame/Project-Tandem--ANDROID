#pragma once
typedef long jmp_buf[32];
int _setjmp(long*) __attribute__((returns_twice));
int setjmp(long*) __attribute__((returns_twice));
void _longjmp(long*, int) __attribute__((noreturn));
void longjmp(long*, int) __attribute__((noreturn));
