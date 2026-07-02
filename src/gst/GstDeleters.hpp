#pragma once

#include <memory>

#if UVC_SENDER_HAVE_GSTREAMER
#include <gst/gst.h>

namespace uvc::gst {

struct GstObjectDeleter {
    template <typename T>
    void operator()(T* object) const {
        if (object != nullptr) {
            gst_object_unref(object);
        }
    }
};

struct GstMessageDeleter {
    void operator()(GstMessage* message) const {
        if (message != nullptr) {
            gst_message_unref(message);
        }
    }
};

struct GErrorDeleter {
    void operator()(GError* error) const {
        if (error != nullptr) {
            g_error_free(error);
        }
    }
};

struct GFreeDeleter {
    void operator()(char* value) const {
        if (value != nullptr) {
            g_free(value);
        }
    }
};

using GstElementPtr = std::unique_ptr<GstElement, GstObjectDeleter>;
using GstBusPtr = std::unique_ptr<GstBus, GstObjectDeleter>;
using GstPadPtr = std::unique_ptr<GstPad, GstObjectDeleter>;
using GstMessagePtr = std::unique_ptr<GstMessage, GstMessageDeleter>;
using GErrorPtr = std::unique_ptr<GError, GErrorDeleter>;
using GCharPtr = std::unique_ptr<char, GFreeDeleter>;

}  // namespace uvc::gst

#endif
