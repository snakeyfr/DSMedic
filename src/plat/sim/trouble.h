// DS Medic in the simulator - the app's requests for memory and for files on
// the card go through trouble.c, which can turn them down. The Makefile puts
// this file in front of every file of src/app and src/core.
// SPDX-License-Identifier: MIT
#ifndef DM_SIM_TROUBLE_H
#define DM_SIM_TROUBLE_H

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

void *sim_malloc(size_t n);
void *sim_calloc(size_t n, size_t size);
void *sim_realloc(void *p, size_t n);
FILE *sim_fopen(const char *path, const char *mode);
int sim_remove(const char *path);
int sim_rename(const char *from, const char *to);
int sim_mkdir(const char *path, mode_t mode);
int sim_fsync(int fd);
int sim_setvbuf(FILE *f, char *buf, int how, size_t n);

#define malloc(n)         sim_malloc(n)
#define calloc(n, size)   sim_calloc(n, size)
#define realloc(p, n)     sim_realloc(p, n)
#define fopen(path, mode) sim_fopen(path, mode)
#define remove(path)      sim_remove(path)
#define rename(from, to)  sim_rename(from, to)
#define mkdir(path, mode) sim_mkdir(path, mode)
#define fsync(fd)         sim_fsync(fd)
#define setvbuf(f, buf, how, n) sim_setvbuf(f, buf, how, n)

#endif
