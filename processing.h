#ifndef PROCESSING_H
#define PROCESSING_H

#define MAX_LINE 256
#define MAX_REASON 64
#define MAX_RISK 16
#define MAX_USER 64

int validate_transaction(char *line, char *reason);
void assign_risk_with_reason(char *line, char *risk_level, char *reason);
void extract_user_id(char *line, char *user_id);

#endif