#ifndef RS_ASSET_DIRECTORY_H
#define RS_ASSET_DIRECTORY_H

/* The caller owns a returned path. An absent optional bank succeeds with NULL. */
int rs_asset_directory(const char *override, const char *bank, char **directory);

#endif
