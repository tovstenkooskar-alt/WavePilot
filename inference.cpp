#include "pilot.hpp"
#include <windows.h>
#define _stdcall __stdcall
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>
namespace wp {
namespace {
struct Network final:Inference{
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR,"WavePilot"};
    Ort::Session session{nullptr};
    string input,output;
    Network(const std::filesystem::path& path){
        Ort::SessionOptions config;
        config.SetIntraOpNumThreads(1);
        config.SetInterOpNumThreads(1);
        env.DisableTelemetryEvents();
        session=Ort::Session(env,path.c_str(),config);
        if(session.GetInputCount()!=1||session.GetOutputCount()!=1)throw std::runtime_error("ONNX I/O");
        Ort::AllocatorWithDefaultOptions allocator;
        input=session.GetInputNameAllocated(0,allocator).get();
        output=session.GetOutputNameAllocated(0,allocator).get();
        auto check=[](const Ort::TypeInfo& info,int n){
            auto desc=info.GetTensorTypeAndShapeInfo();
            if(desc.GetElementType()!=ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT||desc.GetShape()!=vector<int64_t>({1,n,180,320}))
                throw std::runtime_error("ONNX dimensions");
        };
        check(session.GetInputTypeInfo(0),3);
        check(session.GetOutputTypeInfo(0),4);
    }
    Mat predict(const Mat& f)override{
        const int area=320*180;
        std::array<int64_t,4> dims{1,3,180,320};
        vector<float> data(3*area);
        for(int i=0;i<area;i++){
            auto c=f.at<B>(i/320,i%320);
            for(int j=0;j<3;j++)data[i+area*j]=c[2-j]/255.f;
        }
        auto memory=Ort::MemoryInfo::CreateCpu(OrtArenaAllocator,OrtMemTypeDefault);
        auto tensor=Ort::Value::CreateTensor<float>(memory,data.data(),data.size(),dims.data(),4);
        const char* names[]={input.c_str(),output.c_str()};
        auto result=session.Run(Ort::RunOptions{nullptr},names,&tensor,1,names+1,1);
        const float* p=result.front().GetTensorData<float>();
        Mat out(180,320,CV_8UC4,cv::Scalar::all(0));
        for(int i=0;i<area;i++)for(int j=0;j<4;j++)out.at<B>(i/320,i%320)[j]=p[j*area+i]>.82f?255:0;
        return out;
    }
};
}
std::shared_ptr<Inference> loadModel(const std::filesystem::path& path){
    if(path.empty())return {};
    wchar_t exe[32768]={};GetModuleFileNameW(nullptr,exe,32768);
    auto dll=std::filesystem::path(exe).parent_path()/L"onnxruntime.dll";
    static HMODULE h=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!h)throw std::runtime_error("ONNX Runtime");
    auto addr=GetProcAddress(h,"OrtGetApiBase");
    if(!addr)throw std::runtime_error("ONNX API");
    decltype(&OrtGetApiBase) get;
    std::memcpy(&get,&addr,sizeof(get));
    auto api=get()->GetApi(ORT_API_VERSION);
    if(!api)throw std::runtime_error("ONNX API version");
    Ort::InitApi(api);
    return std::make_shared<Network>(path);
}
}

