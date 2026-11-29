#pragma once

#import <UIKit/UIKit.h>

@interface OpenLocoGameDataImporter : NSObject <UIDocumentPickerDelegate>
@property (nonatomic, readonly) BOOL busy;
@property (nonatomic, readonly) BOOL installed;
- (instancetype)initWithHost:(UIViewController*)host status:(UILabel*)status button:(UIButton*)button cancel:(UIButton*)cancel;
- (void)refresh;
- (void)chooseFolder;
@end
