#pragma once
using IOReturn = int;
enum { kIOReturnSuccess, kIOReturnBadArgument, kIOReturnNotReady, kIOReturnNoMemory,
       kIOReturnError, kIOReturnVMError, kIOReturnUnsupported, kIOReturnNoDevice, kIOReturnTimeout,
       kIOReturnBusy = 10, kIOReturnNoResources, kIOReturnNotFound, kIOReturnNotOpen, kIOReturnNotPermitted,
       kIOReturnIOError, kIOReturnNoSpace };

