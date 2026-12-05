
#define BLE_ADDR_STR_LEN 18

void start_advertising(void);
bool is_connection_encrypted(uint16_t conn_handle);
int gap_init(void);
void list_saved_bonds(void);