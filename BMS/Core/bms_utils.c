#include "bms_utils.h"

int binarySearch(uint16_t *nums, uint8_t left, uint8_t right, uint16_t target)
{
    while (left <= right)
    {
        int mid = (right + left) / 2;
        if (nums[mid] == target)
        {
            return mid;
        }
        else if (nums[mid] < target)
        {
            left = mid + 1;
        }
        else if (nums[mid] > target)
        {
            right = mid - 1;
        }
    }
    return -1;
}

int right_bound(uint16_t *nums, uint8_t start_pos, uint8_t end_pos, uint16_t target)
{
    uint16_t left = start_pos;
    uint16_t right = end_pos;

    while (left < right)
    {
        int mid = (left + right) / 2;
        if (nums[mid] == target)
        {
            left = mid + 1;
        }
        else if (nums[mid] < target)
        {
            left = mid + 1;
        }
        else if (nums[mid] > target)
        {
            right = mid;
        }
    }
    if ((left - 1) < start_pos)
    {
        return -1;
    }
    return left - 1;
}

int left_bound(uint16_t *nums, uint16_t start_pos, uint16_t end_pos, uint16_t target)
{
    uint16_t left = start_pos;
    uint16_t right = end_pos;

    while (left < right)
    {
        int mid = (left + right) / 2;
        if (nums[mid] == target)
        {
            right = mid;
        }
        else if (nums[mid] < target)
        {
            left = mid + 1;
        }
        else if (nums[mid] > target)
        {
            right = mid;
        }
    }
    if (left > end_pos)
    {
        return -1;
    }
    return left;
}

void BubbleFloat(float a[], uint32_t n)
{
    float t;
    uint32_t i, j;

    for (i = 1; i < n; i++)
    {
        for (j = 0; j < n - i; j++)
        {
            if (a[j] > a[j + 1])
            {
                t = a[j];
                a[j] = a[j + 1];
                a[j + 1] = t;
            }
        }
    }
}

int cmp_int8_t(const void *e1, const void *e2)
{
    return *(int8_t *)e1 - *(int8_t *)e2;
}

int cmp_uint8_t(const void *e1, const void *e2)
{
    return *(uint8_t *)e1 - *(uint8_t *)e2;
}

int cmp_int16_t(const void *e1, const void *e2)
{
    return *(int16_t *)e1 - *(int16_t *)e2;
}

int cmp_uint16_t(const void *e1, const void *e2)
{
    return *(uint16_t *)e1 - *(uint16_t *)e2;
}

int cmp_float(const void *e1, const void *e2)
{
    if (*(float *)e1 > *(float *)e2)
    {
        return 1;
    }
    return 0;
}

int cmp_double(const void *e1, const void *e2)
{
    if (*(double *)e1 > *(double *)e2)
    {
        return 1;
    }
    return 0;
}

void swap(uint8_t *buf1, uint8_t *buf2, uint32_t width)
{
    uint8_t temp;
    uint32_t i;

    for (i = 0; i < width; i++)
    {
        temp = *buf1;
        *buf1 = *buf2;
        *buf2 = temp;
        buf1++;
        buf2++;
    }
}

void BubbleSort(void *base, uint32_t sz, uint32_t width, int (*cmp)(void *e1, void *e2))
{
    uint32_t i = 0, j = 0;

    for (i = 1; i < sz; i++)
    {
        for (j = 0; j < sz - i; j++)
        {
            if (cmp((uint8_t *)base + j * width, (uint8_t *)base + (j + 1) * width) > 0)
            {
                swap((uint8_t *)base + j * width, (uint8_t *)base + (j + 1) * width, width);
            }
        }
    }
}
