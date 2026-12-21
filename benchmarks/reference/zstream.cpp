// Minimal single-file libzpaq wrapper, without filesystem metadata.
#include "libzpaq.h"
#include <cstdio>
#include <cstdlib>
void libzpaq::error(const char *msg) {
  fprintf(stderr, "%s\n", msg);
  exit(1);
}
struct Input : libzpaq::Reader {
  FILE *f;
  int get() override { return getc(f); }
  int read(char *p, int n) override { return fread(p, 1, n, f); }
};
struct Output : libzpaq::Writer {
  FILE *f;
  void put(int c) override { putc(c, f); }
  void write(const char *p, int n) override { fwrite(p, 1, n, f); }
};
int main(int argc, char **argv) {
  if (argc!=4 || (argv[1][0]!='c' && argv[1][0]!='d')) return 1;
  Input in;
  Output out;
  if (!(in.f=fopen(argv[2],"rb")) || !(out.f=fopen(argv[3],"wbx"))) return 1;
  if (*argv[1]=='c') libzpaq::compress(&in, &out, "5");
  else libzpaq::decompress(&in, &out);
  return ferror(in.f) || ferror(out.f) || fclose(out.f);
}
