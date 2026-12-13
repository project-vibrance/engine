// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/localisation/localisation.h>
#import <Foundation/Foundation.h>

std::string system_locale_tag()
{
    @autoreleasepool
    {
        const char* name = NSLocale.preferredLanguages.firstObject.UTF8String;
        return name ? name : "";
    }
}
