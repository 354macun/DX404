#include "../Source/Dsp.h"
#include <cstdio>
int main(){
  const float sr=44100; int bad=0;
  struct Case{int mode,mfx;};
  std::vector<Case> cases;
  for(int m=0;m<=5;++m) cases.push_back({m,0});
  for(int f=0;f<24;++f) cases.push_back({6,f});
  for(auto cs:cases){
    for(float cv: {0.0f,0.5f,1.0f}){
      dx::FxEngine fx; fx.prepare(sr);
      dx::Params p; p.mode=cs.mode; p.mfx=cs.mfx; p.c1=p.c2=p.c3=cv; p.bpm=120;
      float maxabs=0; bool nan=false;
      std::vector<float> L(512),R(512);
      for(int b=0;b<400;++b){
        for(int i=0;i<512;++i){ float t=(b*512+i)/sr; L[i]=R[i]=0.5f*std::sin(2*3.14159f*220*t)+0.2f*std::sin(2*3.14159f*1500*t);}
        fx.process(L.data(),R.data(),512,p);
        for(int i=0;i<512;++i){ if(!std::isfinite(L[i])||!std::isfinite(R[i])) nan=true; maxabs=std::max(maxabs,std::max(std::fabs(L[i]),std::fabs(R[i])));}
      }
      if(nan||maxabs>20.f){ bad++; std::printf("PROBLEM mode=%d mfx=%d(%s) c=%.1f nan=%d max=%.2f\n",cs.mode,cs.mfx,dx::modeName(cs.mode,cs.mfx),cv,nan,maxabs);}
    }
  }
  std::printf("done, problems=%d\n",bad);
}
