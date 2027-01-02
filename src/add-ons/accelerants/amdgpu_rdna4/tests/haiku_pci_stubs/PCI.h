#ifndef RDNA4_TEST_PCI_H
#define RDNA4_TEST_PCI_H
#include <SupportDefs.h>
typedef struct pci_info {
	uint8 bus, device, function, header_type;
	union {
		struct { uint32 rom_base, rom_base_pci, rom_size; } h0;
	} u;
} pci_info;
typedef struct pci_module_info {
 status_t (*reserve_device)(uint8,uint8,uint8,const char*,void*);
 status_t (*unreserve_device)(uint8,uint8,uint8,const char*,void*);
 uint32 (*read_pci_config)(uint8,uint8,uint8,uint16,uint8);
 void (*write_pci_config)(uint8,uint8,uint8,uint16,uint8,uint32);
} pci_module_info;
#define PCI_command 0x04
#define PCI_header_type_mask 0x7f
#define PCI_header_type_generic 0x00
#define PCI_header_type_PCI_to_PCI_bridge 0x01
#define PCI_rom_base 0x30
#define PCI_rom_enable 0x00000001
#define PCI_rom_address_mask 0xfffff800
#define PCI_command_io 0x0001
#define PCI_command_memory 0x0002
#define PCI_command_master 0x0004
#endif
