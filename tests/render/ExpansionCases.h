// Silent, off-screen review and bounded service-time measurements. No window,
// audio renderer, device reset or presentation is created by these commands.
void ExpansionRead(GpuScene& gpu, Pixels& pixels, unsigned width, unsigned height) {
    const auto deadline = GetTickCount64() + 4000;
    while (GetTickCount64() < deadline) {
        GpuScene::ReadyFrame frame{};
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const auto hr = gpu.TryRead(frame, mapped);
        Hr(hr, "expansion readback");
        if (hr == S_OK) {
            Check(mapped.RowPitch >= width * 4, "expansion stride");
            for (unsigned y = 0; y < height; ++y)
                std::memcpy(pixels.data() + size_t(y) * width * 4,
                            static_cast<const BYTE*>(mapped.pData) + size_t(y) * mapped.RowPitch,
                            width * 4);
            gpu.Unmap(frame.slot);
            return;
        }
        // Cooperative polling; includes driver scheduling and readback wait in
        // the reported latency. It cannot overstate shader-only throughput.
        SwitchToThread();
    }
    throw std::runtime_error("expansion readback watchdog");
}
void ExpansionPerformance(const std::filesystem::path& directory, unsigned first,
                          unsigned last, unsigned frames, unsigned quality) {
    Check(first <= last && frames >= 24 && frames <= 120 && quality <= 2,
          "bounded expansion performance arguments");
    std::filesystem::create_directories(directory);
    constexpr unsigned width = 3840, height = 2160;
    const auto stem = std::to_string(first) + "-" + std::to_string(last) + "-q" + std::to_string(quality);
    std::ofstream csv(directory / ("4k-" + stem + ".csv"));
    Check(bool(csv), "performance destination");
    csv << "id,width,height,quality,frames,meanMs,p50Ms,p95Ms,maxMs,serviceFps,p95Within33ms,deadlineMisses,adapter\n";
    unsigned measuredCount = 0;
    for (unsigned index = 0; index < effects::Count(); ++index) {
        const auto id = effects::At(index)->id;
        if (id < first || id > last) continue;
        ++measuredCount;
        GpuScene gpu;
        Hr(gpu.Initialize(width, height, 731), "4K hardware initialization");
        const auto adapter = gpu.AdapterName();
        Check(adapter != "unknown", "measured hardware adapter identified");
        effects::State state;
        SelectPilot(state, id, quality);
        LONGLONG preparation = 0;
        Activate(gpu, state, width, height, preparation);
        Pixels pixels(size_t(width) * height * 4);
        std::vector<double> times;
        for (unsigned i = 0; i < frames + 12; ++i) {
            const auto time = 200000000 + FrameTime(i, 30, 1);
            auto features = analysis::Synthetic(time, 731);
            // Exercise changing bass/mid/high transients in real mode as well.
            // This samples animated/default-control load, not every parameter combination.
            if (i >= 12 + frames/2) {
                const float pulse = i % 12 < 3 ? 1.0f : .2f;
                features.mode=analysis::Mode::Real; features.realBlend=1;
                features.bass=.4f*pulse;features.mid=.3f*(1.2f-pulse);features.treble=.15f*pulse;
                features.rmsLeft=features.rmsRight=.65f*pulse;features.peak=.95f*pulse;
                for(unsigned k=0;k<32;++k)
                    features.bands[k]=(k<10?features.bass:k<24?features.mid:features.treble)*.3f;
                features.onset=(i%12==0)?1.0f:0.0f;
            }
            const auto begin = std::chrono::steady_clock::now();
            Check(gpu.Submit(time, time + 333333, 4, true, features) == S_OK,
                  "4K frame submitted without drops");
            ExpansionRead(gpu, pixels, width, height);
            const auto end = std::chrono::steady_clock::now();
            if (i >= 12) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
        }
        CheckNative(pixels, width, height);
        std::sort(times.begin(), times.end());
        double sum = 0; for (auto value : times) sum += value;
        const auto mean = sum / times.size();
        const auto p95 = times[size_t(std::ceil(times.size() * .95)) - 1];
        const auto misses = std::count_if(times.begin(),times.end(),[](double ms){return ms>1000.0/30;});
        csv << id << ',' << width << ',' << height << ',' << quality << ',' << frames << ','
            << mean << ',' << times[times.size()/2] << ',' << p95 << ',' << times.back() << ','
            << 1000 / mean << ',' << (p95 <= 1000.0/30) << ',' << misses << ',' << adapter << '\n';
        csv.flush();
        WritePng(directory/(std::to_string(id)+"-4k.png"),pixels,width,height);
        std::printf("4K %u: mean %.2f ms, p95 %.2f ms, %.1f service fps (%s)\n", id, mean, p95,
                    1000 / mean, adapter.c_str());
        std::fflush(stdout);
        // Give the user's desktop a break between these short serial samples.
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    Check(measuredCount > 0, "performance range contains effects");
    Check(bool(csv), "performance write");
}
void ExpansionReview(const std::filesystem::path& directory, const wchar_t* audioPath,
                     unsigned first, unsigned last, unsigned startSeconds = 20) {
    Check(first <= last && startSeconds <= 86400, "expansion review range");
    std::filesystem::create_directories(directory);
    constexpr unsigned width = 1920, height = 1080, frames = 96;
    const LONGLONG origin = LONGLONG(startSeconds) * 10000000;
    OfflineAudio audio(audioPath, origin);
    analysis::FeatureSmoother smoother;
    std::array<analysis::Features, frames> features{};
    for (unsigned i = 0; i < frames; ++i) features[i] = smoother.Apply(audio.At(origin + FrameTime(i,30,1)));
    std::ofstream csv(directory / ("review-" + std::to_string(first) + "-" + std::to_string(last) + ".csv"));
    csv << "id,frame,realAudio,imageChange,litFraction,whiteFraction\n";
    unsigned reviewedCount=0;
    for (unsigned index = 0; index < effects::Count(); ++index) {
        const auto id = effects::At(index)->id;
        if (id < first || id > last) continue;
        ++reviewedCount;
        GpuScene gpu; Hr(gpu.Initialize(width,height,731), "review initialization");
        effects::State state; SelectPilot(state,id); LONGLONG preparation=0;
        Activate(gpu,state,width,height,preparation);
        Pixels pixels(size_t(width)*height*4), previous;
        for (unsigned i=0; i<frames; ++i) {
            const auto time=origin+FrameTime(i,30,1);
            Check(gpu.Submit(time,time+333333,5,true,features[i])==S_OK,"review frame submitted");
            ExpansionRead(gpu,pixels,width,height);
            if (i==31 || i==63 || i==95) {
                CheckNative(pixels,width,height);
                WritePng(directory/(std::to_string(id)+"-"+std::to_string(i)+".png"),pixels,width,height);
            }
            unsigned lit=0,white=0;
            for(size_t p=0;p<pixels.size();p+=16) {
                if(std::max({pixels[p],pixels[p+1],pixels[p+2]})>50)++lit;
                if(std::min({pixels[p],pixels[p+1],pixels[p+2]})>245)++white;
            }
            csv << id << ',' << i << ',' << (features[i].mode==analysis::Mode::Real && features[i].realBlend>.99f)
                << ',' << (previous.empty()?0:PixelDifference(pixels,previous)) << ','
                << double(lit)/(width*height/4) << ',' << double(white)/(width*height/4) << '\n';
            previous=pixels;
        }
        analysis::Features silence{}; silence.mode=analysis::Mode::Real; silence.realBlend=1; silence.silence=true;
        for(unsigned i=0;i<30;++i) {
            const auto time=origin+FrameTime(i,30,1);
            Check(gpu.Submit(time,time+333333,6,true,silence)==S_OK,"review silence");
            ExpansionRead(gpu,pixels,width,height);
        }
        WritePng(directory/(std::to_string(id)+"-quiet.png"),pixels,width,height);
        csv.flush(); std::printf("Reviewed %u: three 1080p moments and silence\n",id);std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    Check(reviewedCount>0,"review range contains effects");
    Check(bool(csv),"review measurements write");
}
