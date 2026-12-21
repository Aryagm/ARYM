#pragma once
#include <future>
#include <span>

// Keep task lifetimes inside each stage, including on exceptions.
template<class F> static void fourWay(F work) {
  array<future<void>,3> tasks;
  for (unsigned i=1;i<4;++i)
    tasks[i-1]=async(launch::async, work, i);
  work(0);
  for (auto &task:tasks) task.get();
}

template<class Predicate> static array<size_t,5> boundariesFor(
    const Bytes &in, Predicate inside) {
  array<size_t,5> cuts{0,0,0,0,in.size()};
  for (unsigned i=1;i<4;++i) {
    size_t p=max(cuts[i-1],in.size()*i/4);
    while (p<in.size() && inside(in[p])) ++p;
    cuts[i]=p;
  }
  return cuts;
}

static void appendParts(Bytes &out, array<Bytes,4> &parts) {
  size_t n=out.size();
  for (auto &p:parts) n+=p.size();
  out.reserve(n);
  for (auto &p:parts) out.insert(out.end(),p.begin(),p.end());
}

static Bytes foldParallel(const Bytes &in) {
  // An upper-case run depends on the following letter, so split at
  // non-letters. A literal marker disables folding for the whole input.
  auto cuts=boundariesFor(in,[](Byte c){return upper(c)||lower(c);});
  array<Bytes,4> parts;
  fourWay([&](unsigned i){
    parts[i]=fold(span<const Byte>(in).subspan(cuts[i],cuts[i+1]-cuts[i]));
  });
  for (unsigned i=0;i<4;++i)
    if (cuts[i]!=cuts[i+1] && parts[i].empty()) return {};
  Bytes out;
  appendParts(out,parts);
  return out;
}

// A case run never extends past a byte that is neither lower case nor a
// marker, so regions split there restore independently in place.
static void unfoldParallel(Bytes &in) {
  auto cuts=boundariesFor(in,[](Byte c){return lower(c)||c==1||c==2;});
  array<size_t,4> kept{};
  fourWay([&](unsigned i){
    size_t written=cuts[i];
    int cap=0;
    for (size_t p=cuts[i];p<cuts[i+1];++p) {
      Byte c=in[p];
      if (c==1||c==2) { cap=c; continue; }
      if (!lower(c)) cap=0;
      in[written++]=cap?c-32:c;
      if (cap==1) cap=0;
    }
    kept[i]=written-cuts[i];
  });
  size_t at=kept[0];
  for (unsigned i=1;i<4;++i) {
    if (at!=cuts[i]) memmove(in.data()+at,in.data()+cuts[i],kept[i]);
    at+=kept[i];
  }
  in.resize(at);
}
