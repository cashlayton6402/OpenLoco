#include "IosGameDataImporter.h"
#include "IosGameData.h"
#include <OpenLoco/Platform/Platform.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dispatch/dispatch.h>
#include <memory>

namespace
{
    namespace Data = OpenLoco::Ios::GameData;

    NSString* failureMessage(const std::exception& error)
    {
        // Filesystem exceptions may contain a private provider path. Keep those local
        // paths out of the UI/logs; report actionable storage/provider advice instead.
        if (dynamic_cast<const std::filesystem::filesystem_error*>(&error) != nullptr)
        {
            return @"Could not access or store the game files. Download the folder in Files, check free iPad storage, then try again. Any previous import is retained or will be recovered on next launch.";
        }
        return [NSString stringWithUTF8String:error.what()] ?: @"Import failed. Try again.";
    }
}

@interface OpenLocoGameDataImporter () {
    std::shared_ptr<std::atomic_bool> _cancelled;
}
@property (nonatomic, weak) UIViewController* host;
@property (nonatomic, strong) UILabel* status;
@property (nonatomic, strong) UIButton* button;
@property (nonatomic, strong) UIButton* cancel;
@property (nonatomic, strong) dispatch_queue_t queue;
@property (nonatomic) BOOL busy;
@property (nonatomic) BOOL installed;
@property (nonatomic) UIBackgroundTaskIdentifier backgroundTask;
@property (nonatomic, strong) NSFileCoordinator* coordinator;
@end

@implementation OpenLocoGameDataImporter
- (instancetype)initWithHost:(UIViewController*)host status:(UILabel*)status button:(UIButton*)button cancel:(UIButton*)cancel
{
    self = [super init];
    if (self)
    {
        self.host = host;
        self.status = status;
        self.button = button;
        self.cancel = cancel;
        self.queue = dispatch_queue_create("io.openloco.game-data", DISPATCH_QUEUE_SERIAL);
        self.backgroundTask = UIBackgroundTaskInvalid;
        [cancel addTarget:self action:@selector(cancelImport) forControlEvents:UIControlEventTouchUpInside];
    }
    return self;
}

- (void)refresh
{
    self.busy = YES;
    self.button.enabled = NO;
    self.status.text = @"Checking stored game data…";
    dispatch_async(self.queue, ^{
        @autoreleasepool
        {
            BOOL installed = NO;
            NSString* message;
            try
            {
                installed = Data::recover(OpenLoco::Platform::getUserDirectory());
                message = installed ? @"Game data is stored on this iPad. Gameplay will be available in a later build." : @"Choose your own Locomotion installation folder in Files. It must contain Data, ObjData and Scenarios.";
            }
            catch (const std::exception& error)
            {
                message = failureMessage(error);
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                self.installed = installed;
                self.busy = NO;
                self.button.enabled = YES;
                self.status.text = message;
                [self.button setTitle:installed ? @"Replace game data…" : @"Import game files…" forState:UIControlStateNormal];
            });
        }
    });
}

- (void)chooseFolder
{
    if (self.busy || self.host.presentedViewController != nil || self.host.view.window == nil)
    {
        return;
    }
    if (self.installed)
    {
        UIAlertController* alert = [UIAlertController alertControllerWithTitle:@"Replace game data?"
                                                                       message:@"Your current copy stays available until the replacement has been copied and checked. Saves are not imported or changed."
                                                                preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
        __weak OpenLocoGameDataImporter* weakSelf = self;
        [alert addAction:[UIAlertAction actionWithTitle:@"Choose folder…"
                                                  style:UIAlertActionStyleDefault
                                                handler:^(UIAlertAction*) {
                                                    // Present after the confirmation has finished dismissing.
                                                    [weakSelf.host dismissViewControllerAnimated:YES
                                                                                      completion:^{
                                                                                          [weakSelf presentPicker];
                                                                                      }];
                                                }]];
        [self.host presentViewController:alert animated:YES completion:nil];
    }
    else
    {
        [self presentPicker];
    }
}

- (void)presentPicker
{
    if (self.busy || self.host.presentedViewController != nil)
    {
        return;
    }
    UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder ] asCopy:NO];
    picker.allowsMultipleSelection = NO;
    picker.delegate = self;
    [self.host presentViewController:picker animated:YES completion:nil];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller
{
    (void)controller;
    self.status.text = self.installed ? @"Import cancelled. Your stored game data is unchanged." : @"Import cancelled. Choose a Locomotion folder when you are ready.";
}

- (void)cancelImport
{
    if (_cancelled)
    {
        _cancelled->store(true);
        [self.coordinator cancel];
        self.cancel.enabled = NO;
        self.status.text = @"Cancelling import…";
    }
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls
{
    (void)controller;
    if (self.busy || urls.count != 1)
    {
        return;
    }
    NSURL* source = urls.firstObject;
    if (![source startAccessingSecurityScopedResource])
    {
        self.status.text = @"Files did not grant access to this folder. Select it again or copy it to On My iPad in Files.";
        return;
    }
    self.busy = YES;
    self.button.enabled = NO;
    self.cancel.hidden = NO;
    self.cancel.enabled = YES;
    self.status.text = @"Checking the selected folder…";
    _cancelled = std::make_shared<std::atomic_bool>(false);
    const auto cancelled = _cancelled;
    self.coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
    NSFileCoordinator* coordinator = self.coordinator;
    __weak OpenLocoGameDataImporter* weakSelf = self;
    self.backgroundTask = [UIApplication.sharedApplication beginBackgroundTaskWithName:@"Import Locomotion data"
                                                                     expirationHandler:^{
                                                                         cancelled->store(true);
                                                                         [coordinator cancel];
                                                                         OpenLocoGameDataImporter* strongSelf = weakSelf;
                                                                         if (strongSelf != nil && strongSelf.backgroundTask != UIBackgroundTaskInvalid)
                                                                         {
                                                                             [UIApplication.sharedApplication endBackgroundTask:strongSelf.backgroundTask];
                                                                             strongSelf.backgroundTask = UIBackgroundTaskInvalid;
                                                                         }
                                                                     }];
    dispatch_async(self.queue, ^{
        @autoreleasepool
        {
            __block NSString* message = nil;
            __block BOOL installed = NO;
            NSError* coordinationError = nil;
            @try
            {
                // Retain the grant until all coordinated reads, copy verification and
                // commit finish. No external URL or bookmark survives the import.
                [coordinator coordinateReadingItemAtURL:source
                                                options:NSFileCoordinatorReadingWithoutChanges
                                                  error:&coordinationError
                                             byAccessor:^(NSURL* readable) {
                                                 try
                                                 {
                                                     const auto support = OpenLoco::Platform::getUserDirectory();
                                                     const auto result = Data::install(std::filesystem::u8path(readable.path.UTF8String), support, *cancelled, [self](size_t done, size_t total) {
                                                         if (done == total || done % 20 == 0 || done == 1)
                                                         {
                                                             dispatch_async(dispatch_get_main_queue(), ^{
                                                                 if (!self->_cancelled->load())
                                                                 {
                                                                     self.status.text = [NSString stringWithFormat:@"Copying and checking game files: %lu of %lu…", static_cast<unsigned long>(done), static_cast<unsigned long>(total)];
                                                                 }
                                                             });
                                                         }
                                                     });
                                                     installed = YES;
                                                     message = [NSString stringWithFormat:@"Imported %lu objects and %lu scenarios. Game data is stored on this iPad. Gameplay will be available in a later build.", static_cast<unsigned long>(result.objects), static_cast<unsigned long>(result.scenarios)];
                                                 }
                                                 catch (const std::exception& error)
                                                 {
                                                     message = failureMessage(error);
                                                 }
                                             }];
                if (!installed && (coordinationError != nil || message == nil))
                {
                    message = cancelled->load() ? @"Import cancelled. Your stored game data is unchanged." : @"Files could not provide the folder. Download it in Files, or copy it to On My iPad, then try again. Your stored game data is unchanged.";
                }
            }
            @finally
            {
                [source stopAccessingSecurityScopedResource];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                self.installed |= installed;
                self.status.text = message;
                self.busy = NO;
                self.button.enabled = YES;
                self.cancel.hidden = YES;
                self.coordinator = nil;
                [self.button setTitle:self.installed ? @"Replace game data…" : @"Import game files…" forState:UIControlStateNormal];
                if (self.backgroundTask != UIBackgroundTaskInvalid)
                {
                    [UIApplication.sharedApplication endBackgroundTask:self.backgroundTask];
                    self.backgroundTask = UIBackgroundTaskInvalid;
                }
            });
        }
    });
}
@end
