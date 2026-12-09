#include "GaneshBackendBase.h"

#include <cstring>
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <spdlog/spdlog.h>

#include <cstdint>
#include <vector>

#include "skia/include/core/SkColorSpace.h"
#include "skia/include/core/SkImageInfo.h"
#include "skia/include/core/SkSurfaceProps.h"
#include "skia/include/gpu/ganesh/GrBackendSurface.h"
#include "skia/include/gpu/ganesh/GrDirectContext.h"
#include "skia/include/gpu/ganesh/SkSurfaceGanesh.h"
#include "skia/include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "skia/include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "skia/include/gpu/ganesh/gl/GrGLInterface.h"
#include "skia/include/gpu/ganesh/gl/GrGLAssembleInterface.h"
#include "skia/include/gpu/ganesh/gl/GrGLTypes.h"

#include "Effect.h"

namespace {

class GLBackend final : public GaneshBackendBase {
public:
    ~GLBackend() override { this->destroy(); }

    bool initialize(int width, int height, bool visible, bool needPresentSurface) override;
    bool setupExampleResources(const SkBitmap& source, const DrawOptions& options) override;
    SkSurface* beginFrame() override { return fWindowSurface.get(); }
    void present() override;
    void destroy() override;
    const char* name() const override { return "Ganesh opengl"; }

private:
    bool wrapDefaultFramebuffer(int width, int height);

    sk_sp<const GrGLInterface> fInterface;
    sk_sp<SkSurface> fWindowSurface;
};

bool GLBackend::initialize(int width, int height, bool visible, bool needPresentSurface) {
    if (!visible) {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    fWindow = glfwCreateWindow(width, height, visible ? "Skia Display" : "offscreen",
                               nullptr, nullptr);
    if (!fWindow) {
        spdlog::critical("[{}:{}] Failed to create GLFW window", __FUNCTION__, __LINE__);
        return false;
    }
    glfwMakeContextCurrent(fWindow);

    // add for use opengl api it must add after init glfw context and before init ganesh
    if (!gladLoadGLLoader((GLADloadproc) glfwGetProcAddress)) {
        spdlog::critical("[{}:{}] Failed to Initialize GLAD", __FUNCTION__, __LINE__);
        return false;
    }

    // 显式用 glfwGetProcAddress 组装 GL 接口，避免依赖 GLX 后端（Wayland 会话下 GLFW 走 EGL）
    // 过滤 egl* 符号：Skia 会借这个回调探测 eglQueryString / eglGetCurrentDisplay 来收集 EGL
    // 扩展，RenderDoc 注入后 GLFW 的 loader 会把它们解析到拦截层并返回无效句柄，导致 SIGSEGV。
    fInterface = GrGLMakeAssembledInterface(
        nullptr,
        [](void*, const char name[]) -> GrGLFuncPtr {
            if (0 == strncmp(name, "egl", 3)) {
                return nullptr;
            }
            return reinterpret_cast<GrGLFuncPtr>(glfwGetProcAddress(name));
        }
    );
    if (!fInterface) {
        spdlog::critical("[{}:{}] can not assemble gl interface!", __FUNCTION__, __LINE__);
        return false;
    }
    if (!fInterface->validate()) {
        spdlog::critical("[{}:{}] gl interface is not valid!", __FUNCTION__, __LINE__);
        return false;
    }

    fContext = GrDirectContexts::MakeGL(fInterface);
    if (!fContext) {
        spdlog::error("{}: can not create GrDirectContext!", __FUNCTION__);
        return false;
    }

    if (needPresentSurface && !this->wrapDefaultFramebuffer(width, height)) {
        return false;
    }
    return true;
}

bool GLBackend::wrapDefaultFramebuffer(int width, int height) {
    // 窗口默认 framebuffer (FBO 0)，GL 惯例 origin 为 BottomLeft
    GrGLFramebufferInfo fbInfo = { .fFBOID = 0, .fFormat = GL_RGBA8 };
    GrBackendRenderTarget renderTarget = GrBackendRenderTargets::MakeGL(width, height, 0, 0, fbInfo);
    if (!renderTarget.isValid()) {
        spdlog::critical("[{}:{}] can not create backend render target for display!", __FUNCTION__, __LINE__);
        return false;
    }

    SkImageInfo imageInfo = SkImageInfo::Make(width, height, kBGRA_8888_SkColorType,
                                              kPremul_SkAlphaType);
    SkSurfaceProps surfaceProps;
    fWindowSurface = SkSurfaces::WrapBackendRenderTarget(
        fContext.get(),
        renderTarget,
        kBottomLeft_GrSurfaceOrigin,
        imageInfo.colorType(),
        imageInfo.refColorSpace(),
        &surfaceProps
    );
    if (!fWindowSurface) {
        spdlog::critical("[{}:{}] can not create window surface!", __FUNCTION__, __LINE__);
        return false;
    }
    return true;
}

void GLBackend::present() {
    if (fWindowSurface) {
        skgpu::ganesh::FlushAndSubmit(fWindowSurface.get());
    }
    if (fWindow) {
        glfwSwapBuffers(fWindow);
    }
}

void GLBackend::destroy() {
    this->releaseOffscreenTarget();
    fWindowSurface.reset();
    fContext.reset();
    fInterface.reset();
    if (fWindow) {
        glfwDestroyWindow(fWindow);
        fWindow = nullptr;
    }
}

bool GLBackend::setupExampleResources(const SkBitmap& bm, const DrawOptions& op) {
    GrDirectContext* dContext = fContext.get();
    if (!dContext) {
        spdlog::error("[{}:{}] can not get direct context!", __FUNCTION__, __LINE__);
        return false;
    }
    SkBitmap rgbaBitmap;

    if (!bm.empty()) {
        spdlog::trace("[{}:{}] setup backend objects with bitmap!", __FUNCTION__, __LINE__);
        SkPixmap originalPixmap;
        const SkPixmap* pixmap = &originalPixmap;
        if (!bm.peekPixels(&originalPixmap)) {
            spdlog::error("[{}:{}] can not peek pixels from bitmap!", __FUNCTION__, __LINE__);
            return false;
        }
        constexpr bool kRRGAISNative = (kN32_SkColorType == kRGBA_8888_SkColorType);
        if (!kRRGAISNative) {
            if (!rgbaBitmap.tryAllocPixels(bm.info().makeColorType(kRGBA_8888_SkColorType))) {
                spdlog::error("[{}:{}] can not alloc memory for rgba pixmap!", __FUNCTION__, __LINE__);
                return false;
            }
            if (!bm.readPixels(rgbaBitmap.pixmap())) {
                spdlog::error("[{}:{}] can not read pixels from bitmap!", __FUNCTION__, __LINE__);
                return false;
            }

            pixmap = &rgbaBitmap.pixmap();
        }

        // use gl
        GLuint texID;
        glGenTextures(1, &texID);
        spdlog::info("[{}:{}] create texture with id {}", __FUNCTION__, __LINE__, texID);
        glBindTexture(GL_TEXTURE_2D, texID);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D,
            0,
            GL_RGBA,
            pixmap->width(), pixmap->height(), 0,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            pixmap->addr()
        );
        glBindTexture(GL_TEXTURE_2D, 0);

        // use skia
        GrGLTextureInfo glTexInfo{.fTarget = GL_TEXTURE_2D, .fID = texID, .fFormat = GL_RGBA8};
        backEndTexture = GrBackendTextures::MakeGL(
            pixmap->width(), pixmap->height(),
            op.fMipMapping,
            glTexInfo
        );
        if (!backEndTexture.isValid()) {
            spdlog::error("[{}:{}] can not create backend texture!", __FUNCTION__, __LINE__);
            return false;
        }
    } // end stage 1

    {
        spdlog::trace("[{}:{}] create offscreen texture by use gl!", __FUNCTION__, __LINE__);
        // ==== step1 create texture by use gl =====
        GLuint texID;
        glGenTextures(1, &texID);
        spdlog::info("[{}:{}] create texture with id {}", __FUNCTION__, __LINE__, texID);
        glBindTexture(GL_TEXTURE_2D, texID);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D,
            0,
            GL_RGBA,
            op.offScreenWidth,
            op.offScreenHeight, 0,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            nullptr
        );

        GLuint fboID;
        glGenFramebuffers(1, &fboID);
        spdlog::info("[{}:{}] create framebuffer with id {}", __FUNCTION__, __LINE__, fboID);
        glBindFramebuffer(GL_FRAMEBUFFER, fboID);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texID, 0);

        // use skia
        SkISize offscreenDims = {op.offScreenWidth, op.offScreenHeight};
        GrGLFramebufferInfo glInfo{.fFBOID = fboID, .fFormat = GL_RGBA8};
        backEndRenderTarget = GrBackendRenderTargets::MakeGL(
            offscreenDims.width(), offscreenDims.height(),
            1, 8, glInfo);
        if (!backEndRenderTarget.isValid()) {
            spdlog::error("[{}:{}] can not create backend render target!", __FUNCTION__, __LINE__);
            return false;
        }

    } // end stage 2

    {
        spdlog::trace("[{}:{}] create offscreen texture render target by use gl!", __FUNCTION__, __LINE__);
        // use gl
        int pixelCnt = op.offScreenWidth * op.offScreenHeight;
        std::vector<uint32_t> pixels(pixelCnt, 0);
        GLuint texID;
        glGenTextures(1, &texID);
        spdlog::debug("{}: create texture with id {}", __FUNCTION__, texID);
        glBindTexture(GL_TEXTURE_2D, texID);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(
            GL_TEXTURE_2D,
            0,
            GL_RGBA,
            op.offScreenWidth,
            op.offScreenHeight,
            0,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            pixels.data()
        );
        glBindTexture(GL_TEXTURE_2D, 0);

        // use skia
        GrGLTextureInfo glTexInfo{.fTarget = GL_TEXTURE_2D, .fID = texID, .fFormat = GL_RGBA8};
        backEndTextureRenderTarget = GrBackendTextures::MakeGL(
            op.offScreenWidth, op.offScreenHeight,
            op.fOffScreenMipMapping,
            glTexInfo
        );
        if (!backEndTextureRenderTarget.isValid()) {
            spdlog::error("{}: can not create backend texture render target!", __FUNCTION__);
            return false;
        }
    } // end stage 3

    return true;
}

}  // namespace

std::unique_ptr<GpuBackend> createGLBackend() {
    return std::make_unique<GLBackend>();
}
