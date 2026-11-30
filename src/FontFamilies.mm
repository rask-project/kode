#include "FontFamilies.h"

#include <QSet>

#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>

namespace kode
{

QStringList monospacedFontFamilies()
{
    QSet<QString> families;
    @autoreleasepool {
        NSDictionary *const traits
        {
            @{(id) kCTFontSymbolicTrait : @(kCTFontTraitMonoSpace)}
        };
        CTFontDescriptorRef const wanted
        {
            CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef) @{(id) kCTFontTraitsAttribute : traits})
        };
        NSSet *const mandatory{[NSSet setWithObject:(id) kCTFontTraitsAttribute]};
        NSArray *const matches{
            CFBridgingRelease(CTFontDescriptorCreateMatchingFontDescriptors(wanted, (__bridge CFSetRef) mandatory))
        };
        CFRelease(wanted);
        for (id match in matches) {
            NSString *const family{CFBridgingRelease(
                CTFontDescriptorCopyAttribute((__bridge CTFontDescriptorRef) match, kCTFontFamilyNameAttribute)
            )};
            if (family != nil && ![family hasPrefix:@"."]) {
                families.insert(QString::fromNSString(family));
            }
        }
    }
    return {families.cbegin(), families.cend()};
}

} // namespace kode
