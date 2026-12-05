
#define BLE_ADDR_STR_LEN 18

void adv_status_update(void);
bool is_connection_encrypted(uint16_t conn_handle);
int gap_init(void);
void list_saved_bonds(void);
void gap_set_pairing(bool val);