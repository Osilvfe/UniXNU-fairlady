#pragma once
using IOReturn = int;
enum { kIOReturnSuccess, kIOReturnBadArgument, kIOReturnNotReady, kIOReturnNoMemory,
       kIOReturnError, kIOReturnVMError, kIOReturnUnsupported, kIOReturnNoDevice, kIOReturnTimeout };
