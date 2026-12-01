#include "FileTypes.h"

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace kode
{

bool isKnownNonTextType(const QString &fileName)
{
    NSString *const extension{fileName.toNSString().pathExtension};
    if (extension.length == 0) {
        return false;
    }
    UTType *const type{[UTType typeWithFilenameExtension:extension]};
    return type != nil && !type.dynamic && ![type conformsToType:UTTypeText];
}

bool conformsToType(const QString &fileName, const QString &type)
{
    NSString *const extension{fileName.toNSString().pathExtension};
    UTType *const wanted{[UTType typeWithIdentifier:type.toNSString()]};
    if (extension.length == 0 || wanted == nil) {
        return false;
    }
    UTType *const found{[UTType typeWithFilenameExtension:extension]};
    return found != nil && [found conformsToType:wanted];
}

} // namespace kode
