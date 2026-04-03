#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "processing.h"

int validate_transaction(char *line, char *reason) {
    char copy[MAX_LINE];
    char *token;
    char *fields[5];
    int field_count = 0;

    strcpy(copy, line);

    token = strtok(copy, ",\n");
    while (token != NULL && field_count < 5) {
        fields[field_count++] = token;
        token = strtok(NULL, ",\n");
    }

    if (field_count != 5) {
        strcpy(reason, "missing_field");
        return 0;
    }

    for (int i = 0; i < 5; i++) {
        if (strlen(fields[i]) == 0) {
            strcpy(reason, "missing_field");
            return 0;
        }
    }

    char *endptr;
    double amount = strtod(fields[2], &endptr);

    if (*endptr != '\0') {
        strcpy(reason, "non_numeric_amount");
        return 0;
    }

    if (amount <= 0) {
        strcpy(reason, "negative_amount");
        return 0;
    }

    strcpy(reason, "valid");
    return 1;
}

void assign_risk_with_reason(char *line, char *risk_level, char *reason) {
    char copy[MAX_LINE];
    char *token;
    char *fields[5];
    int field_count = 0;

    strcpy(copy, line);

    token = strtok(copy, ",\n");
    while (token != NULL && field_count < 5) {
        fields[field_count++] = token;
        token = strtok(NULL, ",\n");
    }

    if (field_count != 5) {
        strcpy(risk_level, "LOW");
        strcpy(reason, "invalid_format");
        return;
    }

    double amount = atof(fields[2]);
    char *category = fields[4];

    if (amount > 10000) {
        strcpy(risk_level, "HIGH");
        strcpy(reason, "amount_over_10000");
    } else if (strcmp(category, "luxury") == 0 && amount > 3000) {
        strcpy(risk_level, "HIGH");
        strcpy(reason, "luxury_high_spend");
    } else if (amount >= 5000) {
        strcpy(risk_level, "MEDIUM");
        strcpy(reason, "medium_amount");
    } else {
        strcpy(risk_level, "LOW");
        strcpy(reason, "normal_transaction");
    }
}

void extract_user_id(char *line, char *user_id) {
    char copy[MAX_LINE];
    char *token;
    int field_count = 0;

    strcpy(copy, line);

    token = strtok(copy, ",\n");
    while (token != NULL) {
        if (field_count == 1) {
            strcpy(user_id, token);
            return;
        }

        field_count++;
        token = strtok(NULL, ",\n");
    }

    strcpy(user_id, "unknown");
}