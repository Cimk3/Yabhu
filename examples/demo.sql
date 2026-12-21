CREATE DATABASE IF NOT EXISTS demo;
USE demo;
CREATE TABLE departments (
    id BIGINT PRIMARY KEY AUTO_INCREMENT,
    name VARCHAR(50) NOT NULL UNIQUE
);
CREATE TABLE employees (
    id BIGINT PRIMARY KEY AUTO_INCREMENT,
    department_id BIGINT REFERENCES departments(id),
    name VARCHAR(50) NOT NULL,
    salary DOUBLE DEFAULT 8000,
    active BOOLEAN DEFAULT TRUE
);
INSERT INTO departments (name) VALUES ('Engineering'), ('Design'), ('Research');
INSERT INTO employees (department_id, name, salary, active) VALUES
    (1, 'Alice', 12000, TRUE),
    (1, 'Bob', 9500, TRUE),
    (2, 'Cara', 10500, FALSE);
ALTER TABLE employees ADD COLUMN level VARCHAR(10) DEFAULT 'P5';
CREATE INDEX idx_employees_name ON employees(name);
SELECT d.name, COUNT(e.id) AS employee_count, AVG(e.salary) AS average_salary
FROM departments AS d
LEFT JOIN employees AS e ON d.id = e.department_id
GROUP BY d.name
HAVING COUNT(e.id) >= 0
ORDER BY d.name;
SELECT name, salary, level FROM employees WHERE name LIKE 'A%' OR salary BETWEEN 10000 AND 12000;
BEGIN;
UPDATE employees SET salary = salary + 500 WHERE id = 1;
ROLLBACK;
SELECT id, name, salary, level FROM employees WHERE id IN (1, 2) ORDER BY id;
SHOW CREATE TABLE employees;
