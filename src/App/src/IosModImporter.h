#pragma once
#import <UIKit/UIKit.h>

@interface OpenLocoModImporter : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, readonly) BOOL busy;
- (instancetype)initWithHost:(UIViewController*)host status:(UILabel*)status;
- (void)chooseFile;
- (void)manageInstalled;
@end
