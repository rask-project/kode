#include "TypeIcons.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <memory>

namespace kode
{

namespace
{

struct ContextRelease {
    void operator()(CGContextRef context) const noexcept { CGContextRelease(context); }
};

struct ColorSpaceRelease {
    void operator()(CGColorSpaceRef space) const noexcept { CGColorSpaceRelease(space); }
};

} // namespace

QImage typeIcon(const QString &extension, QSize size)
{
    QImage image{size, QImage::Format_ARGB32_Premultiplied};
    image.fill(Qt::transparent);
    @autoreleasepool {
        UTType *const found{extension.isEmpty() ? nil : [UTType typeWithFilenameExtension:extension.toNSString()]};
        NSImage *const icon{[NSWorkspace.sharedWorkspace iconForContentType:found != nil ? found : UTTypeData]};
        const std::unique_ptr<CGColorSpace, ColorSpaceRelease> space{CGColorSpaceCreateWithName(kCGColorSpaceSRGB)};
        const std::unique_ptr<CGContext, ContextRelease> context{CGBitmapContextCreate(
            image.bits(),
            static_cast<size_t>(image.width()),
            static_cast<size_t>(image.height()),
            8,
            static_cast<size_t>(image.bytesPerLine()),
            space.get(),
            static_cast<uint32_t>(kCGImageAlphaPremultipliedFirst) | static_cast<uint32_t>(kCGBitmapByteOrder32Host)
        )};
        if (icon == nil || context == nullptr) {
            return image;
        }
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context.get() flipped:NO];
        [icon drawInRect:NSMakeRect(0, 0, image.width(), image.height())
                fromRect:NSZeroRect
               operation:NSCompositingOperationSourceOver
                fraction:1.0];
        [NSGraphicsContext restoreGraphicsState];
    }
    return image;
}

} // namespace kode
