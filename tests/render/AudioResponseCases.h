// Fixed-size causal intervention replay. This measures image response, never FPS.
// All streams have identical seeds, times and prehistory. Only one audio range
// changes, so autonomous camera/palette motion cannot pass as audio response.
double PixelDifference(const Pixels& a, const Pixels& b) {
    double sum = 0;
    for (size_t p = 0; p < a.size(); p += 4)
        for (unsigned c = 0; c < 3; ++c)
            sum += std::abs(int(a[p+c])-int(b[p+c]));
    return sum / (a.size()/4 * 3 * 255.0);
}
analysis::Features ResponseFixture(unsigned frame, unsigned lane) {
    analysis::Features f{};
    f.mode = analysis::Mode::Real; f.realBlend = 1;
    const float accent = frame >= 24 && frame < 27 ? 1.0f : 0.0f;
    const float strength = lane == 4 ? .15f : 1.0f;
    const float low = .025f + (lane == 1 || lane == 4 ? accent*.13f*strength : 0);
    const float mid = .018f + (lane == 2 ? accent*.09f : 0);
    const float high = .002f + (lane == 3 ? accent*.025f : 0);
    f.bass=low; f.mid=mid; f.treble=high;
    f.rmsLeft=f.rmsRight=std::sqrt(low*low+mid*mid+high*high)*1.4f;
    f.peak=f.rmsLeft*2;
    for(unsigned k=0;k<32;++k)
        f.bands[k]=k<10?low/std::sqrt(10.0f):k<24?mid/std::sqrt(14.0f):high/std::sqrt(8.0f);
    // No global onset hint: spectral articulation must work independently.
    for(unsigned k=0;k<128;++k)
        f.left[k]=f.right[k]=low*std::sin(k*.14f)+mid*std::sin(k*.75f)+high*std::sin(k*2.4f);
    return f;
}
void AudioResponseAudit(const std::filesystem::path& directory, unsigned firstId, unsigned lastId) {
    Check(firstId<=lastId,"audio response range");
    std::filesystem::create_directories(directory);
    std::ofstream csv(directory/L"response.csv");
    Check(bool(csv), "audio response destination");
    csv << "id,lane,autonomousStep,firstFrameDelta,peakCueDelta,changedFraction\n";
    constexpr unsigned width=256,height=144,frames=36;
    unsigned reviewed=0;
    for (unsigned index = 0; index < effects::Count(); ++index) {
        const auto id = effects::At(index)->id;
        if(id<firstId || id>lastId)continue;
        ++reviewed;
        auto gpu=std::make_unique<GpuScene>();
        Hr(gpu->Initialize(width,height,731,{},true),"response GPU");
        effects::State state; SelectPilot(state,id); LONGLONG preparation=0;
        Activate(*gpu,state,width,height,preparation);
        std::array<Pixels,frames> control;
        double automatic=0;
        for(unsigned lane=0;lane<5;++lane) {
            analysis::FeatureSmoother smoother;
            double first=0,peak=0,coverage=0;
            for(unsigned frame=0;frame<frames;++frame) {
                const auto time=200000000+FrameTime(frame,30,1);
                auto f=ResponseFixture(frame,lane); f.time=time;
                f=smoother.Apply(f);
                Hr(gpu->Submit(time,time+333333,10+lane,true,f),"response frame");
                auto pixels=Read(*gpu,width,height,true);
                if(lane==0) {
                    control[frame]=pixels;
                    if(frame>=24 && frame<27) automatic+=PixelDifference(pixels,control[frame-1])/3;
                } else if(frame>=24 && frame<30) {
                    const double delta=PixelDifference(pixels,control[frame]);
                    if(frame==24)first=delta;
                    peak=std::max(peak,delta);
                    unsigned changed=0;
                    for(size_t p=0;p<pixels.size();p+=4)
                        if(std::max({std::abs(int(pixels[p])-int(control[frame][p])),
                            std::abs(int(pixels[p+1])-int(control[frame][p+1])),
                            std::abs(int(pixels[p+2])-int(control[frame][p+2]))})>12)++changed;
                    coverage=std::max(coverage,double(changed)/(width*height));
                }
                if(frame==25 && lane<4) {
                    const auto name=std::string(effects::Find(id)->key)+"-"+std::to_string(lane)+".png";
                    WritePng(directory/name,pixels,width,height);
                }
            }
            if(lane)csv<<id<<','<<lane<<','<<automatic<<','<<first<<','<<peak<<','<<coverage<<'\n';
            Hr(gpu->ValidateEffectState(),"response finite state");
        }
        Hr(gpu->ValidateDeviceMessages(),"response D3D messages");
        std::printf("Audio response audit %u\n",id); std::fflush(stdout);
    }
    Check(reviewed>0,"audio response range contains effects");
    Check(bool(csv),"audio response write");
}

void TrackResponseAudit(const std::filesystem::path& directory, const wchar_t* path) {
    // Short real-audio temporal audit. Save numbers only, no movie or sequence.
    constexpr unsigned width=160,height=90,frames=300;
    constexpr LONGLONG origin=200000000;
    std::filesystem::create_directories(directory);
    OfflineAudio audio(path,origin);
    analysis::FeatureSmoother smoother;
    std::array<analysis::Features,frames> features{};
    for(unsigned i=0;i<frames;++i) features[i]=smoother.Apply(audio.At(origin+FrameTime(i,30,1)));
    std::ofstream csv(directory/L"track-response.csv");
    Check(bool(csv),"track response destination");
    csv<<"id,frame,seconds,real,rawSpectrumChange,lowAttack,midAttack,highAttack,imageChange\n";
    for (unsigned index = 0; index < effects::Count(); ++index) {
        const auto id = effects::At(index)->id;
        auto gpu=std::make_unique<GpuScene>();
        Hr(gpu->Initialize(width,height,731),"track response GPU");
        effects::State state;SelectPilot(state,id);LONGLONG preparation=0;
        Activate(*gpu,state,width,height,preparation);
        effects::MusicResponse music;Pixels previous;
        for(unsigned i=0;i<frames;++i) {
            const auto time=origin+FrameTime(i,30,1);
            music.Update(features[i],1.0f/30,i==0);
            Hr(gpu->Submit(time,time+333333,20,true,features[i]),"track response frame");
            auto pixels=Read(*gpu,width,height);
            if(i>=30) {
                double change=0;
                for(unsigned k=0;k<32;++k)change+=std::abs(features[i].bands[k]-features[i-1].bands[k]);
                csv<<id<<','<<i<<','<<double(time)/10000000<<','
                    <<(features[i].mode==analysis::Mode::Real && features[i].realBlend>.99f)<<','
                    <<change<<','<<music.accents[0]<<','<<music.accents[1]<<','<<music.accents[2]<<','
                    <<PixelDifference(pixels,previous)<<'\n';
            }
            previous=std::move(pixels);
        }
        Hr(gpu->ValidateEffectState(),"track response finite state");
        std::printf("Track response audit %u\n",id);std::fflush(stdout);
    }
    Check(bool(csv),"track response write");
}
