#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>
using namespace juce;
constexpr int mode=RACK_MODE;
struct Param {const char* id; const char* name; float lo,hi,def;};
static constexpr Param common[]={{"input","INPUT dB",-18,18,0},{"output","OUTPUT dB",-18,18,0},{"mix","MIX %",0,100,100}};
static constexpr Param controls[5][7]={
{{"a","FLUX",0,100,25},{"b","BIAS",0,100,50},{"c","HEAD BUMP",0,100,20},{"d","SPEED Hz",35,110,65},{"e","HF LOSS",0,100,15},{"f","DENSITY",0,100,20},{"g","ASYMMETRY",0,100,15}},
{{"a","THRESHOLD dB",-60,0,-24},{"b","FREQ Hz",1800,12000,5500},{"c","RANGE dB",0,18,6},{"d","ATTACK ms",0.2,30,3},{"e","RELEASE ms",20,350,100},{"f","SILK",0,100,25},{"g","STEEL",0,100,15}},
{{"a","DELAY ms",0,12,0},{"b","PHASE deg",0,180,0},{"c","FOCUS Hz",40,4000,250},{"d","POLARITY",0,1,0},{"e","IRON",0,100,20},{"f","LF BODY",0,100,10},{"g","HF DAMP",0,100,0}},
{{"a","CROSSOVER Hz",80,500,180},{"b","WIDTH %",0,180,100},{"c","SIDE DRIVE",0,100,25},{"d","MID DRIVE",0,100,15},{"e","AIR",0,100,20},{"f","DEPTH",0,100,20},{"g","SIDE TRIM dB",-12,6,0}},
{{"a","CAPSULE dB",0,10,4},{"b","FOCUS Hz",6000,10000,8000},{"c","SMOOTH dB",0,10,4},{"d","SENS dB",-30,0,-12},{"e","FET",0,100,25},{"f","IRON",0,100,20},{"g","SHEEN dB",0,4,1}}};
static constexpr const char* names[]={"MAGNETIC FORGE","SILK & STEEL","PHASECRAFT","DEPTH CHARGE","BUTTER 84"};
static constexpr const char* subtitles[]={"MAGNETIC RECORDING AMPLIFIER","DUAL CHARACTER DYNAMIC FILTER","MICROPHONE ALIGNMENT AMPLIFIER","STEREOPHONIC DEPTH MATRIX","SDC VOICING AMPLIFIER"};
static float db(float x){return std::pow(10.f,x/20.f);}
static float lp(float x,float& z,float f,float sr){z+=(1-std::exp(-6.2831853f*std::min(f,sr*.45f)/sr))*(x-z);return z;}
static float sat(float x,float drive,float bias){float k=1+drive*5;return (std::tanh(k*x+bias)-std::tanh(bias))/(k*(1-std::tanh(bias)*std::tanh(bias)));}
struct Engine {
 float low=0, high=0, aux=0, env=0, dc=0, ap=0;
 float z1=0,z2=0,iron=0,air=0,prevF=0,prevI=0;
 // Antiderivative antialiasing, normalized small-signal asymmetric soft saturation.
 static float aa(float x,float& prev,float drive,float bias){
   float k=1+drive*4, norm=k*(1-std::tanh(bias)*std::tanh(bias));
   auto primitive=[&](float v){float u=k*v+bias;float a=std::abs(u);return (a+std::log1p(std::exp(-2*a))-.69314718056f)/k-std::tanh(bias)*v;};
   float d=x-prev, mid=(x+prev)*.5f;
   float y=std::abs(d)>.0005f?(primitive(x)-primitive(prev))/(d*norm):(std::tanh(k*mid+bias)-std::tanh(bias))/norm;
   prev=x;return y;
 } std::vector<float> delay; int pos=0;
 void reset(int n){low=high=aux=env=dc=ap=z1=z2=iron=air=prevF=prevI=0;delay.assign(n,0);pos=0;}
 float tick(float x,const std::array<float,7>& p,float sr,float linked,float& reduction){
   float y=x;
   if constexpr(mode==0){
     float lo=lp(x,low,p[3],sr), band=lo-lp(lo,aux,p[3]*.32f,sr);
     float v=x+band*p[2]*.012f;
     float level=lp(std::abs(v),env,35,sr);
     float dense=1/(1+p[5]*.025f*level);
     reduction=std::max(reduction,-20*std::log10(dense));
     y=sat(v*dense,p[0]*.01f,(p[1]-50)*.008f+p[6]*.004f);
     float h=lp(y,high,15000-p[4]*105,sr);
     y+=(h-y)*p[4]*.01f;
   } else if constexpr(mode==1){
     float band=lp(x,low,std::min(p[1]*1.5f,sr*.4f),sr)-lp(x,high,p[1]*.65f,sr);
     float target=std::max(0.f,20*std::log10(std::max(linked,1e-9f))-p[0]);
     target=std::min(p[2],target*.7f);
     float k=1-std::exp(-1000/(sr*(target>env?p[3]:p[4])));
     env+=k*(target-env); reduction=std::max(reduction,env);
     y=x+band*(db(-env)-1);
     y=sat(y,p[5]*.005f,.18f*p[5]*.01f);
     y+=p[6]*.01f*(sat(band,.8f,0)-band)*.65f;
   } else if constexpr(mode==2){
     delay[(size_t)pos]=x;
     float d=p[0]*sr*.001f; int n=(int)d; float frac=d-n;
     int a=(pos-n+(int)delay.size())%(int)delay.size(), b=(a+(int)delay.size()-1)%(int)delay.size();
     float v=delay[(size_t)a]*(1-frac)+delay[(size_t)b]*frac;
     pos=(pos+1)%(int)delay.size();
     float t=std::tan(3.14159265f*std::min(p[2],sr*.4f)/sr), k=(1-t)/(1+t);
     float all=-k*v+ap; ap=v+k*all;
     float w=p[1]/180.f;
     y=v+(all-v)*w; // phase blend; intermediate settings also alter magnitude
     y*=p[3]>.5f?-1.f:1.f;
     y+=lp(y,low,110,sr)*p[5]*.006f;
     y=sat(y,p[4]*.01f,.12f);
     y+=(lp(y,high,6500,sr)-y)*p[6]*.01f;
   } else if constexpr(mode==4){
     // Broad peaking compensation with independently controlled dynamic depth.
     float target=std::min(p[2],std::max(0.f,linked-p[3])*.8f);
     env+=(1-std::exp(-1/(sr*(target>env?.0025f:.085f))))*(target-env);
     reduction=std::max(reduction,env);
     float A=db(-(p[0]+env)*.5f), w=6.2831853f*std::min(p[1],sr*.42f)/sr;
     float alpha=std::sin(w)/(2*.85f), co=std::cos(w), den=1+alpha/A;
     float b0=(1+alpha*A)/den,b1=-2*co/den,b2=(1-alpha*A)/den,a1=b1,a2=(1-alpha/A)/den;
     y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;
     float f=p[4]*.01f, m=p[5]*.01f;
     float fet=aa(y,prevF,f,.22f*f);
     // ADAA introduces averaging; blended response requires measurement.
     y+=(fet-y)*f;
     float bass=lp(y,iron,150,sr);
     float colored=aa(bass,prevI,m,.05f*m);
     y+=(colored-bass)*m;
     y+=(y-lp(y,air,13500,sr))*(db(p[6])-1);
   }
   return y;
 }
};
class Rack : public AudioProcessor {
public:
 AudioProcessorValueTreeState state;
 std::array<Engine,2> e; std::array<float,2> detector{}, detector2{}, dryDc{}, sideLow{};
 float sr=44100, midLow=0, sideAir=0; std::atomic<float> meter{0},peak{0};
 std::array<SmoothedValue<float>,10> sm;
 static AudioProcessorValueTreeState::ParameterLayout layout(){
   AudioProcessorValueTreeState::ParameterLayout l;
   auto add=[&](Param p){l.add(std::make_unique<AudioParameterFloat>(ParameterID{p.id,1},p.name,NormalisableRange<float>(p.lo,p.hi,p.id==String("d")&&mode==2?1.f:0.001f),p.def));};
   for(auto p:common)add(p);for(auto p:controls[mode])add(p);return l;
 }
 Rack():AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true).withOutput("Output",AudioChannelSet::stereo(),true)),state(*this,nullptr,"Rack",layout()){}
 const String getName()const override{return names[mode];}
 bool acceptsMidi()const override{return false;} bool producesMidi()const override{return false;} bool isMidiEffect()const override{return false;}
 double getTailLengthSeconds()const override{return mode==2?.012:0;}
 int getNumPrograms()override{return 1;}int getCurrentProgram()override{return 0;}void setCurrentProgram(int)override{} const String getProgramName(int)override{return {};}void changeProgramName(int,const String&)override{}
 bool isBusesLayoutSupported(const BusesLayout& l)const override {auto o=l.getMainOutputChannelSet();return (o==AudioChannelSet::mono()||o==AudioChannelSet::stereo())&&o==l.getMainInputChannelSet();}
 void prepareToPlay(double s,int)override{
   sr=(float)s;for(auto& q:e)q.reset((int)(sr*.015)+8);detector={};detector2={};dryDc={};sideLow={};midLow=sideAir=0;
   for(int i=0;i<10;++i){sm[i].reset(s,.025);sm[i].setCurrentAndTargetValue(value(i));}
 }
 float value(int i){return state.getRawParameterValue(i<3?common[i].id:controls[mode][i-3].id)->load();}
 void releaseResources()override{}
 void processBlock(AudioBuffer<float>& buf,MidiBuffer&)override{
   ScopedNoDenormals nd;for(int i=0;i<10;++i)sm[i].setTargetValue(value(i));
   int ch=buf.getNumChannels();float gr=0,pk=0;
   if(ch<1||ch>2)return;
   for(int n=0;n<buf.getNumSamples();++n){
     float in=db(sm[0].getNextValue()),out=db(sm[1].getNextValue()),mix=sm[2].getNextValue()*.01f;
     std::array<float,7> p;for(int j=0;j<7;++j)p[j]=sm[j+3].getNextValue();
     float x[2]={buf.getSample(0,n),ch==2?buf.getSample(1,n):buf.getSample(0,n)}, y[2]={};
     if constexpr(mode==3){
       float m=(x[0]+x[1])*.5f*in,s=(x[0]-x[1])*.5f*in;
       float slo=lp(s,sideLow[0],p[0],sr), shi=s-slo;
       float air=shi-lp(shi,sideAir,4500,sr);
       float ms=sat(m,p[3]*.01f,.12f);
       float ml=lp(ms,midLow,220,sr);
       ms+=ml*p[5]*.006f;
       float ss=sat(shi,p[2]*.01f,.08f)*p[1]*.01f+air*p[4]*.006f;
       ss*=db(p[6]);
       y[0]=ms+ss;y[1]=ms-ss;
       gr=std::max(gr,std::abs(ss));
     }else{
       float linked=mode==4?-100.f:0.f;
       if constexpr(mode==1||mode==4)for(int c=0;c<ch;++c){
         float v=x[c]*in;
         float b=lp(v,detector[c],std::min(p[1]*1.5f,sr*.45f),sr)-lp(v,detector2[c],p[1]*.65f,sr);
         if constexpr(mode==4){
           float h=std::abs(b), total=std::abs(v);
           e[c].low+=(1-std::exp(-1/(sr*.012f)))*(h-e[c].low);
           e[c].high+=(1-std::exp(-1/(sr*.012f)))*(total-e[c].high);
           // Spectral prominence relative to broadband level, not absolute loudness.
           linked=std::max(linked,20*std::log10(std::max(e[c].low,1e-8f)/std::max(e[c].high,1e-7f)));
         }else linked=std::max(linked,std::abs(b));
       }
       for(int c=0;c<ch;++c)y[c]=e[c].tick(x[c]*in,p,sr,linked,gr);
     }
     for(int c=0;c<ch;++c){
       float wet=y[c]-lp(y[c],dryDc[c],8,sr);
       float v=(x[c]*(1-mix)+wet*mix)*out;
       if(!std::isfinite(v))v=0;
       buf.setSample(c,n,v);pk=std::max(pk,std::abs(v));
     }
   }
   peak.store(pk);meter.store(gr);
 }
 bool hasEditor()const override{return true;} AudioProcessorEditor* createEditor()override;
 void getStateInformation(MemoryBlock& b)override{if(auto xml=state.copyState().createXml())copyXmlToBinary(*xml,b);}
 void setStateInformation(const void* d,int n)override{if(auto xml=getXmlFromBinary(d,n))if(xml->hasTagName(state.state.getType()))state.replaceState(ValueTree::fromXml(*xml));}
};
class MetalKnob:public LookAndFeel_V4{
public:
 Colour accent=Colour(0xffcc9a54);
 void drawRotarySlider(Graphics& g,int x,int y,int w,int h,float pos,float start,float end,Slider&)override{
   float r=std::min(w,h)*.32f,cx=x+w*.5f,cy=y+h*.47f,a=start+pos*(end-start);
   for(int i=0;i<=10;++i){float q=start+(end-start)*i/10;g.setColour(i==5?accent:Colour(0xffd8d2c6));g.drawLine(cx+std::sin(q)*(r+5),cy-std::cos(q)*(r+5),cx+std::sin(q)*(r+10),cy-std::cos(q)*(r+10),i==5?2.f:1.f);}
   g.setColour(Colours::black.withAlpha(.65f));g.fillEllipse(cx-r+2,cy-r+5,2*r,2*r);
   g.setGradientFill(ColourGradient(Colour(0xff55585b),cx-r,cy-r,Colour(0xff08090a),cx+r,cy+r,false));g.fillEllipse(cx-r,cy-r,2*r,2*r);
   g.setColour(Colour(0xff070809));g.drawEllipse(cx-r,cy-r,2*r,2*r,1.5f);
   for(int i=0;i<32;++i){float q=i*6.2831853f/32;g.setColour(Colour(0xff151719));g.drawLine(cx+std::sin(q)*(r-4),cy+std::cos(q)*(r-4),cx+std::sin(q)*(r-1),cy+std::cos(q)*(r-1),1.3f);}
   g.setGradientFill(ColourGradient(Colour(0xffa8aaab),cx-r*.7f,cy-r*.7f,Colour(0xff393b3e),cx+r*.7f,cy+r*.7f,false));g.fillEllipse(cx-r*.68f,cy-r*.68f,r*1.36f,r*1.36f);
   g.setColour(Colours::black.withAlpha(.5f));g.drawEllipse(cx-r*.68f,cy-r*.68f,r*1.36f,r*1.36f,1);
   g.setColour(accent);g.drawLine(cx+std::sin(a)*r*.35f,cy-std::cos(a)*r*.35f,cx+std::sin(a)*r*.84f,cy-std::cos(a)*r*.84f,3);
 }
};
class Panel:public AudioProcessorEditor,private Timer{
 Rack& p;MetalKnob lf; std::array<Slider,10> knobs;std::array<Label,10> labels;
 std::array<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>,10> links;
 Colour panel,accent;Image metal;
public:
 Panel(Rack& r):AudioProcessorEditor(r),p(r){
  const uint32 backgrounds[]={0xff46372d,0xff233d43,0xff30363e,0xff322b40,0xff4b473a};
  const uint32 accents[]={0xffe5b775,0xff8cd5cb,0xffe7c665,0xffdbabdf,0xfff3d89a};
  panel=Colour(backgrounds[mode]);accent=Colour(accents[mode]);lf.accent=accent;
  for(int i=0;i<10;++i){auto par=i<3?common[i]:controls[mode][i-3];auto& s=knobs[i];s.setLookAndFeel(&lf);s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);s.setTextBoxStyle(Slider::TextBoxBelow,false,72,17);s.setColour(Slider::textBoxTextColourId,Colour(0xffe2dfd5));s.setColour(Slider::textBoxBackgroundColourId,Colour(0xff101214));s.setColour(Slider::textBoxOutlineColourId,Colour(0xff696b6b));s.setNumDecimalPlacesToDisplay(i>=3&&par.hi>100?0:1);addAndMakeVisible(s);labels[i].setText(par.name,dontSendNotification);labels[i].setJustificationType(Justification::centred);labels[i].setFont(Font(11.f,Font::bold));labels[i].setColour(Label::textColourId,Colour(0xffe9e5d9));addAndMakeVisible(labels[i]);links[i]=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(p.state,par.id,s);}
  setSize(1140,mode==2?220:340);startTimerHz(24);
 }
 ~Panel()override{stopTimer();for(auto& s:knobs)s.setLookAndFeel(nullptr);}
 void resized()override{
  bool compact=mode==2;int x0=compact?220:60, ww=compact?86:102, top=compact?78:155;
  for(int i=0;i<10;++i){labels[i].setBounds(x0+i*ww,top,ww,18);knobs[i].setBounds(x0+i*ww,top+19,ww,compact?104:125);}
 }
 void paint(Graphics& g)override{
  auto b=getLocalBounds().toFloat();g.fillAll(Colour(0xff131416));
  g.setGradientFill(ColourGradient(panel.brighter(.28f),0,0,panel.darker(.65f),0,b.getHeight(),false));g.fillRect(b.reduced(24,4));
  Random rng(42);for(int y=6;y<getHeight()-5;++y){g.setColour((y%2?Colours::white:Colours::black).withAlpha(.012f+rng.nextFloat()*.025f));g.drawHorizontalLine(y,25,getWidth()-25);}
  g.setColour(Colour(0xff08090a));g.fillRect(0,0,24,getHeight());g.fillRect(getWidth()-24,0,24,getHeight());
  for(int x:{12,getWidth()-12})for(int y:{20,getHeight()-20}){g.setColour(Colour(0xff050607));g.fillEllipse((float)x-7,(float)y-7,14,14);g.setGradientFill(ColourGradient(Colour(0xffa6a6a6),(float)x-4,(float)y-4,Colour(0xff343638),(float)x+5,(float)y+5,false));g.fillEllipse((float)x-5,(float)y-5,10,10);g.setColour(Colour(0xff141414));g.drawLine((float)x-3,(float)y+3,(float)x+3,(float)y-3,1.7f);}
  g.setColour(panel.brighter(.65f));g.drawRect(26,5,getWidth()-52,getHeight()-10,1);g.setColour(Colour(0xff141517));g.drawHorizontalLine(getHeight()-7,26,getWidth()-26);
  g.setColour(accent);g.setFont(Font(24.f,Font::bold));g.drawText(names[mode],44,15,460,32,Justification::centredLeft);
  g.setColour(Colour(0xffe4ded1));g.setFont(Font(12.f,Font::bold));g.drawText(subtitles[mode],45,48,500,18,Justification::centredLeft);
  g.setFont(Font(11.f));g.drawText("BOB AUDIO  /  CHARACTER RACK",getWidth()-260,15,210,20,Justification::centredRight);
  if(mode!=2){
    auto meterBox=Rectangle<float>(575,39,490,91);g.setColour(Colour(0xff090a0b));g.fillRoundedRectangle(meterBox.expanded(5),5);g.setGradientFill(ColourGradient(Colour(0xffe9d4a0),575,39,Colour(0xff9e794b),575,130,false));g.fillRoundedRectangle(meterBox,2);
    float v=std::clamp((20*std::log10(std::max(p.peak.load(),.00001f))+36)/36,0.f,1.f);
    g.setColour(Colour(0xff30271d));for(int i=0;i<=12;++i){float xx=600+i*36;g.drawLine(xx,55,xx,65,i%3==0?2.f:1.f);if(i%3==0){g.setFont(10);g.drawText(String(-36+i*3),int(xx)-15,67,30,12,Justification::centred);}}
    g.setColour(Colour(0xffa32f22));g.drawLine(820,120,600+432*v,53,2.2f);g.setColour(Colour(0xff30271d));g.fillEllipse(814,114,12,12);g.setFont(Font(11.f,Font::bold));g.drawText("OUTPUT LEVEL  /  dBFS",610,103,420,15,Justification::centred);
  }else{g.setColour(Colour(0xff111615));g.fillRoundedRectangle(44,88,150,89,5);g.setColour(accent);g.setFont(Font(22.f,Font::bold));g.drawText(String(p.value(3),2)+" ms",45,94,148,35,Justification::centred);g.setFont(12);g.drawText("ALIGNMENT DELAY",45,135,148,24,Justification::centred);}
  g.setColour(accent);g.fillEllipse(getWidth()-62.f,getHeight()-25.f,8,8);
  g.setColour(Colour(0xffc9c5ba));g.setFont(10);g.drawText("POWER",getWidth()-108,getHeight()-28,42,14,Justification::centred);
 }
 void timerCallback()override{repaint();}
};
AudioProcessorEditor* Rack::createEditor(){return new Panel(*this);}
AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new Rack();}
