#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include <fstream>
#include <cmath>
#include <chrono>
extern juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
int main(){
 juce::ScopedJuceInitialiser_GUI init;
 std::ofstream csv("butter84-response.csv");
 csv<<"channels,frequency,correction_percent,input_rms,output_rms,gain_db,phase_deg_latency_removed,latency_samples,mean_block_ms\n";
 bool pass=true;
 for(int ch:{1,2})for(float correction:{0.f,100.f}){
  std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
  auto layout=p->getBusesLayout();layout.inputBuses.set(0,ch==1?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo());layout.outputBuses.set(0,ch==1?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo());
  if(!p->setBusesLayout(layout))return 2;
  auto set=[&](const char* id,float value){for(auto* q:p->getParameters())if(auto* r=dynamic_cast<juce::RangedAudioParameter*>(q))if(r->paramID==id){r->setValueNotifyingHost(r->convertTo0to1(value));return true;}return false;};
  if(!set("a",correction)||!set("b",8)||!set("c",0)||!set("d",5)||!set("e",0)||!set("f",0)||!set("g",0)||!set("mix",100)||!set("input",0)||!set("output",0))return 3;
  p->prepareToPlay(44100,512);
  for(int freq:{20,30,100,1000,3000,4000,5000,6000,7000,8000,9000,10000,12000,14000,16000,20000}){
   double xx=0,yy=0,re=0,im=0,ms=0;int samples=0;double w=juce::MathConstants<double>::twoPi*freq/44100;
   juce::AudioBuffer<float> audio(ch,512);juce::MidiBuffer midi;
   for(int block=0;block<100;++block){
    for(int n=0;n<512;++n){float v=.125f*std::sin(w*(block*512+n));for(int c=0;c<ch;++c)audio.setSample(c,n,v);}
    auto t=std::chrono::steady_clock::now();p->processBlock(audio,midi);ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
    if(block<12)continue;
    for(int n=0;n<512;++n){double a=w*(block*512+n-p->getLatencySamples()),x=.125*std::sin(a),y=audio.getSample(0,n);if(!std::isfinite(y))return 4;xx+=x*x;yy+=y*y;re+=y*std::sin(a);im+=y*std::cos(a);samples++;}
   }
   double gain=10*std::log10(yy/xx),phase=std::atan2(im,re)*180/juce::MathConstants<double>::pi;
   csv<<ch<<','<<freq<<','<<correction<<','<<std::sqrt(xx/samples)<<','<<std::sqrt(yy/samples)<<','<<gain<<','<<phase<<','<<p->getLatencySamples()<<','<<ms/100<<'\n';
   std::cout<<"MEASURE "<<ch<<"ch "<<freq<<"Hz correction="<<correction<<" gain="<<gain<<" phase="<<phase<<" ms="<<ms/100<<std::endl;
   if(freq==8000&&correction==100&&std::abs(gain+4.94)>.3)pass=false;
   if(freq==8000&&correction==0&&std::abs(gain)>.1)pass=false;
   if((freq==16000||freq==20000)&&std::abs(gain)>.1)pass=false;
  }
  p->releaseResources();
 }
 return pass?0:5;
}