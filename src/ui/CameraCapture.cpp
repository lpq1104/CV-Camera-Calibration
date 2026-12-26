// Enumerate camera devices and capture frames on a dedicated worker thread.

#include "CameraCapture.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <cstring>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl.h>
#include <cmath>
#include <limits>
using Microsoft::WRL::ComPtr;
#endif

namespace camcalib::ui {
#ifdef Q_OS_WIN
namespace {
void check(HRESULT hr, const QString& operation) {
    if (FAILED(hr)) throw std::runtime_error((operation + QStringLiteral(" (0x%1)")
        .arg(static_cast<quint32>(hr),8,16,QLatin1Char('0'))).toStdString());
}
struct Runtime {
    HRESULT com = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    bool started = false;
    Runtime() {
        if (FAILED(com) && com!=RPC_E_CHANGED_MODE) check(com,QStringLiteral("初始化摄像头环境失败"));
        const HRESULT hr=MFStartup(MF_VERSION);
        if(FAILED(hr)) { if(SUCCEEDED(com))CoUninitialize(); check(hr,QStringLiteral("启动视频采集失败")); }
        started=true;
    }
    ~Runtime() { if(started)MFShutdown(); if(SUCCEEDED(com))CoUninitialize(); }
};
QString attributeString(IMFAttributes* attributes, REFGUID key) {
    WCHAR* value=nullptr; UINT32 length=0;
    check(attributes->GetAllocatedString(key,&value,&length),QStringLiteral("读取摄像头信息失败"));
    const QString text=QString::fromWCharArray(value,static_cast<int>(length)); CoTaskMemFree(value); return text;
}
}
struct CameraCapture::SampleState {
    std::mutex mutex;
    std::condition_variable ready;
    bool received = false;
    HRESULT status = S_OK;
    DWORD flags = 0;
    ComPtr<IMFSample> sample;

    class Callback final : public Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFSourceReaderCallback> {
    public:
        explicit Callback(std::shared_ptr<SampleState> state) : state_(std::move(state)) {}
        STDMETHODIMP OnReadSample(HRESULT status, DWORD, DWORD flags, LONGLONG, IMFSample* sample) override {
            {
                std::lock_guard lock(state_->mutex);
                state_->status = status;
                state_->flags = flags;
                state_->sample = sample;
                state_->received = true;
            }
            state_->ready.notify_one();
            return S_OK;
        }
        STDMETHODIMP OnFlush(DWORD) override { return S_OK; }
        STDMETHODIMP OnEvent(DWORD, IMFMediaEvent*) override { return S_OK; }
    private:
        std::shared_ptr<SampleState> state_;
    };
};
#else
struct CameraCapture::SampleState {};
#endif

QVector<CameraDevice> availableCameras(QString* error) {
    if(error)error->clear();
    QVector<CameraDevice> result;
#ifdef Q_OS_WIN
    try {
        Runtime runtime;
        ComPtr<IMFAttributes> attributes;
        check(MFCreateAttributes(&attributes,1),QStringLiteral("创建采集属性失败"));
        check(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),QStringLiteral("设置视频类型失败"));
        IMFActivate** devices=nullptr; UINT32 count=0;
        check(MFEnumDeviceSources(attributes.Get(),&devices,&count),QStringLiteral("枚举摄像头失败"));
        // Always release the complete COM array, including on malformed device metadata.
        try {
            for(UINT32 i=0;i<count;++i) result.push_back({
                attributeString(devices[i],MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME),
                attributeString(devices[i],MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK)});
        } catch(...) { for(UINT32 i=0;i<count;++i)devices[i]->Release(); CoTaskMemFree(devices); throw; }
        for(UINT32 i=0;i<count;++i)devices[i]->Release(); CoTaskMemFree(devices);
    } catch(const std::exception& e) { if(error)*error=QString::fromUtf8(e.what()); }
#else
    if(error)*error=QStringLiteral("此采集入口目前支持 Windows 内置摄像头及 USB 摄像头。");
#endif
    return result;
}

CameraCapture::CameraCapture(QString id,QObject* parent)
    : QThread(parent),deviceId_(std::move(id)),samples_(std::make_shared<SampleState>()) {}
CameraCapture::~CameraCapture() { stop(); wait(); }
void CameraCapture::stop() {
#ifdef Q_OS_WIN
    {
        std::lock_guard lock(samples_->mutex);
        stopped_=true;
    }
    samples_->ready.notify_one();
#else
    stopped_=true;
#endif
}
void CameraCapture::run() {
#ifdef Q_OS_WIN
    try {
        Runtime runtime;
        ComPtr<IMFAttributes> attributes;
        check(MFCreateAttributes(&attributes,2),QStringLiteral("创建采集属性失败"));
        check(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),QStringLiteral("设置视频类型失败"));
        check(attributes->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
            reinterpret_cast<LPCWSTR>(deviceId_.utf16())),QStringLiteral("设置摄像头失败"));
        ComPtr<IMFMediaSource> media;
        check(MFCreateDeviceSource(attributes.Get(),&media),QStringLiteral("无法打开摄像头，请检查系统相机权限、设备连接及其他软件占用"));
        // Declare the guard after the media source, before the reader, so cleanup
        // releases the reader, shuts down the source, then shuts down MF.
        struct Shutdown {
            IMFMediaSource* media;
            ~Shutdown() { media->Shutdown(); }
        } shutdown{media.Get()};
        if(stopped_)return;
        attributes.Reset(); check(MFCreateAttributes(&attributes,2),QStringLiteral("创建预览属性失败"));
        check(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING,TRUE),QStringLiteral("启用像素转换失败"));
        auto callback = Microsoft::WRL::Make<SampleState::Callback>(samples_);
        if (!callback) throw std::bad_alloc();
        check(attributes->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, callback.Get()),
            QStringLiteral("设置异步摄像头读取失败"));
        check(attributes->SetUINT32(MF_SOURCE_READER_DISCONNECT_MEDIASOURCE_ON_SHUTDOWN,TRUE),
            QStringLiteral("设置摄像头释放方式失败"));
        ComPtr<IMFSourceReader> reader;
        check(MFCreateSourceReaderFromMediaSource(media.Get(),attributes.Get(),&reader),QStringLiteral("创建摄像头预览失败"));
        reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE);
        check(reader->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM,TRUE),QStringLiteral("选择视频流失败"));
        // Prefer a native format near 1280x720; never resize captured photographs.
        ComPtr<IMFMediaType> best;
        double bestScore=std::numeric_limits<double>::infinity();
        for(DWORD i=0;!stopped_;++i) {
            ComPtr<IMFMediaType> type;
            if(FAILED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,i,&type)))break;
            UINT32 w=0,h=0; GUID subtype{};
            if(FAILED(MFGetAttributeSize(type.Get(),MF_MT_FRAME_SIZE,&w,&h)) || !w || !h)continue;
            if(SUCCEEDED(type->GetGUID(MF_MT_SUBTYPE,&subtype)) && subtype==MFVideoFormat_MJPG)continue;
            const double score=std::abs(std::log(double(w)*h/(1280.0*720.0)));
            if(score<bestScore) { best=type;bestScore=score; }
        }
        if(best)reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,best.Get());
        ComPtr<IMFMediaType> rgb;
        check(MFCreateMediaType(&rgb),QStringLiteral("创建像素格式失败"));
        rgb->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);rgb->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32);
        check(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,rgb.Get()),QStringLiteral("摄像头不支持当前预览格式"));
        while(!stopped_) {
            DWORD flags=0; ComPtr<IMFSample> sample;
            const auto readError = QStringLiteral("摄像头读取失败，设备可能已断开或被占用");
            check(reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,nullptr,nullptr,nullptr,nullptr),readError);
            {
                std::unique_lock lock(samples_->mutex);
                if (!samples_->ready.wait_for(lock,std::chrono::seconds(5),
                    [this]{ return stopped_ || samples_->received; }))
                    throw std::runtime_error("摄像头读取超时，请检查设备连接");
                if (stopped_) break;
                check(samples_->status,readError);
                flags=samples_->flags;
                sample=std::move(samples_->sample);
                samples_->received=false;
            }
            if(flags & (MF_SOURCE_READERF_ERROR|MF_SOURCE_READERF_ENDOFSTREAM))
                throw std::runtime_error("摄像头视频流已停止，请检查连接后重新开启预览");
            if(!sample || pendingFrame_)continue;
            ComPtr<IMFMediaType> current;
            check(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,&current),QStringLiteral("读取图像尺寸失败"));
            UINT32 w=0,h=0;
            check(MFGetAttributeSize(current.Get(),MF_MT_FRAME_SIZE,&w,&h),QStringLiteral("读取图像尺寸失败"));
            if(!w || !h || w>16384 || h>16384)throw std::runtime_error("摄像头图像尺寸无效");
            ComPtr<IMFMediaBuffer> buffer; check(sample->ConvertToContiguousBuffer(&buffer),QStringLiteral("读取视频缓冲失败"));
            QImage frame;
            ComPtr<IMF2DBuffer> twoDimensional;
            if(SUCCEEDED(buffer.As(&twoDimensional))) {
                BYTE* scan=nullptr; LONG pitch=0;
                check(twoDimensional->Lock2D(&scan,&pitch),QStringLiteral("锁定视频帧失败"));
                frame=QImage(static_cast<int>(w),static_cast<int>(h),QImage::Format_RGB32);
                if(!frame.isNull() && std::abs(pitch)>=static_cast<LONG>(w*4))
                    for(UINT32 y=0;y<h;++y)memcpy(frame.scanLine(y),scan+static_cast<qint64>(y)*pitch,w*4);
                else frame=QImage();
                twoDimensional->Unlock2D();
            } else {
                BYTE* bytes=nullptr; DWORD length=0;
                check(buffer->Lock(&bytes,nullptr,&length),QStringLiteral("锁定视频帧失败"));
                UINT32 storedStride=w*4; current->GetUINT32(MF_MT_DEFAULT_STRIDE,&storedStride);
                const LONG stride=static_cast<LONG>(storedStride);
                const quint64 pitch=static_cast<quint64>(std::abs(static_cast<qint64>(stride)));
                if(pitch>=w*4 && pitch*h<=length) {
                    frame=QImage(static_cast<int>(w),static_cast<int>(h),QImage::Format_RGB32);
                    if(!frame.isNull())for(UINT32 y=0;y<h;++y)
                        memcpy(frame.scanLine(y),bytes+pitch*(stride<0 ? h-1-y : y),w*4);
                }
                buffer->Unlock();
            }
            if(frame.isNull())throw std::runtime_error("摄像头返回了无效视频帧");
            pendingFrame_=true; emit frameReady(frame);
        }
    } catch(const std::exception& e) {
        if(!stopped_)emit cameraError(QString::fromUtf8(e.what()));
    }
#else
    emit cameraError(QStringLiteral("当前平台尚未提供摄像头采集后端。"));
#endif
}
}
