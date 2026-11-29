#pragma once

#import <UIKit/UIKit.h>

@interface OpenLocoGameControls : UIViewController
@property (nonatomic) BOOL panMode;
@property (nonatomic, copy) void (^onAction)(NSString*);
@end
