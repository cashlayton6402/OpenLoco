#include "IosModImporter.h"
#include "IosModData.h"
#include <OpenLoco/Platform/Platform.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dispatch/dispatch.h>
#include <memory>

@interface OpenLocoModImporter ()
@property (nonatomic, weak) UIViewController* host;
@property (nonatomic, strong) UILabel* status;
@property (nonatomic, readwrite) BOOL busy;
@end

@implementation OpenLocoModImporter
- (instancetype)initWithHost:(UIViewController*)host status:(UILabel*)status
{
    self = [super init];
    if (self)
    {
        self.host = host;
        self.status = status;
    }
    return self;
}

- (void)chooseFile
{
    if (self.busy || self.host.presentedViewController != nil)
    {
        return;
    }
    UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeData ] asCopy:NO];
    picker.delegate = self;
    picker.allowsMultipleSelection = NO;
    self.busy = YES;
    [self.host presentViewController:picker animated:YES completion:nil];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller
{
    (void)controller;
    self.busy = NO;
    self.status.text = @"Mod import cancelled. Installed files are unchanged.";
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls
{
    (void)controller;
    if (urls.count != 1)
    {
        self.busy = NO;
        return;
    }
    NSURL* url = urls.firstObject;
    // The file stays read-only in its provider. Import runs only while the engine is stopped.
    self.status.text = @"Checking and importing mod files…";
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    __block UIBackgroundTaskIdentifier task = UIBackgroundTaskInvalid;
    task = [UIApplication.sharedApplication beginBackgroundTaskWithExpirationHandler:^{
        cancelled->store(true);
    }];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const BOOL access = [url startAccessingSecurityScopedResource];
        __block NSString* message = @"Could not read the mod. Download it in Files and try again.";
        NSFileCoordinator* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        NSError* error = nil;
        [coordinator coordinateReadingItemAtURL:url
                                        options:0
                                          error:&error
                                     byAccessor:^(NSURL* readable) {
                                         try
                                         {
                                             const auto summary = OpenLoco::Ios::Mods::install(std::filesystem::path(readable.fileSystemRepresentation), OpenLoco::Platform::getUserDirectory(), *cancelled);
                                             message = [NSString stringWithFormat:@"Imported %lu objects and %lu scenarios. Tap Play game to load them. Choose new objects in the scenario editor; saved games keep their existing object set.", (unsigned long)summary.objects, (unsigned long)summary.scenarios];
                                         }
                                         catch (const std::filesystem::filesystem_error&)
                                         {
                                             message = @"Could not store mod files. Check free storage and download the file in Files, then try again.";
                                         }
                                         catch (const std::exception& failure)
                                         {
                                             message = [NSString stringWithUTF8String:failure.what()] ?: @"Mod import failed.";
                                         }
                                     }];
        if (access)
        {
            [url stopAccessingSecurityScopedResource];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            self.status.text = message;
            self.busy = NO;
            if (task != UIBackgroundTaskInvalid)
            {
                [UIApplication.sharedApplication endBackgroundTask:task];
            }
        });
    });
}
@end
