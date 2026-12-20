#include "IosModImporter.h"
#include "IosModData.h"
#include <OpenLoco/Platform/Platform.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dispatch/dispatch.h>
#include <memory>

@interface OpenLocoInstalledMods : UITableViewController
@property (nonatomic, copy) void (^finished)(void);
@property (nonatomic, strong) UILabel* status;
@end

@implementation OpenLocoInstalledMods {
    std::vector<OpenLoco::Ios::Mods::InstalledPack> _packs;
}
- (void)viewDidLoad
{
    [super viewDidLoad];
    self.title = @"Imported mods";
    self.tableView.rowHeight = 72;
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone target:self action:@selector(done)];
    [self reloadPacks];
}
- (void)done
{
    if (!self.view.userInteractionEnabled)
    {
        return;
    }
    [self dismissViewControllerAnimated:YES completion:self.finished];
}
- (void)reloadPacks
{
    try
    {
        _packs = OpenLoco::Ios::Mods::installed(OpenLoco::Platform::getUserDirectory());
        [self.tableView reloadData];
    }
    catch (const std::exception& e)
    {
        self.status.text = [NSString stringWithUTF8String:e.what()];
        [self done];
    }
}
- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section
{
    (void)tableView;
    (void)section;
    return _packs.size();
}
- (NSString*)tableView:(UITableView*)tableView titleForFooterInSection:(NSInteger)section
{
    (void)tableView;
    (void)section;
    return _packs.empty() ? @"No imported mods. Use Import mods to add a pack." : @"Select a pack to view its contents and uninstall it. Saved games that use a removed asset will need that pack reimported.";
}
- (UITableViewCell*)tableView:(UITableView*)tableView cellForRowAtIndexPath:(NSIndexPath*)indexPath
{
    UITableViewCell* cell = [tableView dequeueReusableCellWithIdentifier:@"mod"];
    if (!cell)
    {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:@"mod"];
    }
    const auto& pack = _packs.at(indexPath.row);
    cell.textLabel.text = [NSString stringWithUTF8String:pack.name.c_str()];
    cell.detailTextLabel.text = [NSString stringWithFormat:@"%lu objects · %lu maps · %.1f MB", (unsigned long)pack.files.objects, (unsigned long)pack.files.scenarios, pack.bytes / 1000000.0];
    cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    return cell;
}
- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath
{
    [tableView deselectRowAtIndexPath:indexPath animated:YES];
    const auto pack = _packs.at(indexPath.row);
    NSMutableString* details = [NSMutableString stringWithString:@"Contents:\n"];
    for (const auto& item : pack.contents)
    {
        [details appendFormat:@"%@\n", [NSString stringWithUTF8String:item.c_str()]];
    }
    [details appendString:@"\nUninstalling removes this imported pack. Your saved games and original game files are kept. Saves using these assets will need the pack reimported."];
    UIAlertController* alert = [UIAlertController alertControllerWithTitle:[NSString stringWithUTF8String:pack.name.c_str()] message:details preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Uninstall pack"
                                              style:UIAlertActionStyleDestructive
                                            handler:^(UIAlertAction* action) {
                                                (void)action;
                                                self.view.userInteractionEnabled = NO;
                                                self.modalInPresentation = YES;
                                                self.navigationController.modalInPresentation = YES;
                                                self.navigationItem.rightBarButtonItem.enabled = NO;
                                                dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                                                    NSString* message;
                                                    try
                                                    {
                                                        OpenLoco::Ios::Mods::uninstall(OpenLoco::Platform::getUserDirectory(), pack.id);
                                                        message = @"Mod pack uninstalled. Tap Play game to reload the object and scenario lists.";
                                                    }
                                                    catch (const std::exception& e)
                                                    {
                                                        message = [NSString stringWithUTF8String:e.what()];
                                                    }
                                                    dispatch_async(dispatch_get_main_queue(), ^{
                                                        self.status.text = message;
                                                        self.view.userInteractionEnabled = YES;
                                                        self.modalInPresentation = NO;
                                                        self.navigationController.modalInPresentation = NO;
                                                        self.navigationItem.rightBarButtonItem.enabled = YES;
                                                        [self reloadPacks];
                                                    });
                                                });
                                            }]];
    [self presentViewController:alert animated:YES completion:nil];
}
@end

@interface OpenLocoModImporter () <UIAdaptivePresentationControllerDelegate>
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

- (void)manageInstalled
{
    if (self.busy || self.host.presentedViewController != nil)
    {
        return;
    }
    self.busy = YES;
    OpenLocoInstalledMods* list = [[OpenLocoInstalledMods alloc] initWithStyle:UITableViewStyleInsetGrouped];
    list.status = self.status;
    __weak OpenLocoModImporter* weakSelf = self;
    list.finished = ^{
        weakSelf.busy = NO;
    };
    UINavigationController* navigation = [[UINavigationController alloc] initWithRootViewController:list];
    navigation.modalPresentationStyle = UIModalPresentationFormSheet;
    [self.host presentViewController:navigation
                            animated:YES
                          completion:^{
                              navigation.presentationController.delegate = self;
                          }];
}
- (void)presentationControllerDidDismiss:(UIPresentationController*)presentationController
{
    (void)presentationController;
    self.busy = NO;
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
                                             if (summary.scenarios != 0)
                                             {
                                                 message = [NSString stringWithFormat:@"Imported %lu objects, %lu scenarios and %lu editor landscapes. Tap Play game. Find scenarios under New Game and landscapes in Scenario Editor > Load Landscape.", (unsigned long)summary.objects, (unsigned long)(summary.scenarios - summary.landscapes), (unsigned long)summary.landscapes];
                                             }
                                             else
                                             {
                                                 message = [NSString stringWithFormat:@"Imported %lu objects. Tap Play game to load them. Choose new objects in the scenario editor; saved games keep their existing object set.", (unsigned long)summary.objects];
                                             }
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
