#pragma once

#import <UIKit/UIKit.h>

@interface OpenLocoGameDataImporter : NSObject <UIDocumentPickerDelegate>
- (instancetype)initWithHost:(UIViewController*)host status:(UILabel*)status button:(UIButton*)button cancel:(UIButton*)cancel;
- (void)refresh;
- (void)chooseFolder;
@end
